#!/usr/bin/env python3
"""The release FULL.PRG started from the desktop and quit back to it, checked in Hatari (STATUS.md "Hard disk, steps 2 to
4"; src/desktop.c).

    python3 atari/release/desktop_check.py              # every run; exit status 0 = all judged right
    python3 atari/release/desktop_check.py menu ste     # some of them

THE MACHINE: EmuTOS, 1 MB, a hard disk folder whose C:\\FMP holds the game's files and C:\\FMP\\AUTO the program: the
folder the game starts in is not the one its files are in. The desktop (Hatari's --auto) starts a small parent there,
launcher.S, which runs FULL.PRG twice as a desktop would, with a breakpoint before and after each run. In every run that
ends, what the game changes is compared with what it was: the exception vectors, the system variables of disk errors and
the key click, the VBL queue, the MFP's registers, the resolution, the palette, the screen's address and the free memory;
the keyboard's reset is seen; and the second start takes a key, so the keyboard is TOS's again.

THE RUNS:
  menu      from a medium resolution desktop: Esc in the menu; started again: a click on the quit button
  game      PROBLEM2 loaded; K then N: the turn goes on; K then Y; started again: the intro, then Undo and Y in
            the set-up screen
  ste       game's on an STE (its DMA sound and video), in low resolution
  computer  PROBLEM2, K held in the computer's turn: asked after it; Y
  scores    PROBLEM2, the turn number set to the last: the winner, the scores, a key: back to the desktop
  setup     a new game, Undo then N, then Undo and Y, in the players' set-up screen
  image     menu's on the image of a real hard disk (disk_check.py's), the TOS's own file system under the program
  missing   CREDITS.PAK not there: named, a key, the desktop
  deployment  the last deployment file not there: named
  mono      a monochrome monitor: refused, a key, the desktop
  memory    512 KB: refused, a key, the desktop
"""
import re
import struct
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
sys.path.insert(0, str(HERE))
import smoke                                                        # noqa: E402
import release                                                      # noqa: E402
import splice                                                       # noqa: E402
from disk_check import F2, F5, HardDiskImage, KEY_SECONDS, RETURN, SETTLE_SECONDS, StepFailed, loaded_at   # noqa: E402
from hatari_headless import HeadlessSession, action_file, poke_byte                # noqa: E402

ESC, F1, K, N, Y, UNDO = 0x01, 0x3b, 0x25, 0x31, 0x15, 0x61
STACK_BYTES, TEXT_BYTES, RAM_BYTES = 128, 100, 0x100000   # texts_on_stack: how far it looks, a text's longest, the machine's RAM
SCREEN_BYTES, SCREEN_ROW_BYTES = 32000, 160
QUIT_FACE, QUIT_FACE_COLOUR = (273, 11), 5       # include/menu.h: a point of the button beside its word
LAST_TURN = 25                                   # include/players.h
QUIT_BUTTON = (290, 15)                          # a point of include/menu.h's QUIT_BUTTON_*
LAUNCHER_PATH = "C:\\FMP\\AUTO\\LAUNCHER.PRG"
# what the exit must leave as it was: {name: (address, bytes)}
AREAS = {"vectors": (0x08, 0x178), "etv": (0x400, 0x0c), "conterm": (0x484, 1), "screen_base": (0x44e, 4),
         "vblqueue": (0x456, 4), "palette": (0xff8240, 32), "resolution": (0xff8260, 1), "video": (0xff8201, 3),
         "mfp_enables": (0xfffa07, 0x12)}
MFP_ENABLES = {0: "IERA", 2: "IERB", 12: "IMRA", 14: "IMRB", 16: "VR"}   # of mfp_enables' bytes: the rest are live
VBL_SLOTS_BYTES = 32
STE_VIDEO = {"line width": 0xff820f, "pixel shift": 0xff8265, "DMA control": 0xff8901}   # 0, on an STE


def launcher(path):
    """launcher.S as a GEMDOS program; its labels' offsets"""
    obj, raw = path.with_suffix(".o"), path.with_suffix(".bin")
    splice.run([splice.CROSS + "gcc", "-mcpu=68000", "-c", HERE / "launcher.S", "-o", obj])
    splice.run([splice.CROSS + "objcopy", "-O", "binary", "-j", ".text", obj, raw])
    code = raw.read_bytes()
    code += bytes(len(code) % 2)
    listing = subprocess.run([splice.CROSS + "nm", str(obj)], check=True, capture_output=True, text=True).stdout
    offsets = {name: int(at, 16) for at, _, name in (line.split() for line in listing.splitlines())}
    path.write_bytes(splice.PRG_HEADER.pack(splice.PRG_MAGIC, len(code), 0, 0, 0, 0, 0, 0) + code
                     + release.encode_reloc_table([offsets["launcher_base"]]))
    return offsets


class Desktop:
    """a boot to the launcher; then the game's runs"""
    def __init__(self, name, without=(), low=False, replace=(), image=False):
        self.name, self.work, self.problems = name, smoke.OUT / name, []
        drive = smoke.stage_drive(name, smoke.RELEASE_PRG)
        game = drive / "FMP"
        game.mkdir()
        for path in list(drive.iterdir()):
            if path != game:
                path.rename(game / path.name)
        for missing in without:
            (game / missing).unlink()
        self.offsets = launcher(self.work / "LAUNCHER.PRG")
        (self.work / "LAUNCHER.PRG").rename(game / "AUTO" / "LAUNCHER.PRG")
        argv = smoke.hatari_command() + ["--trace", "ikbd_cmds"]   # to hatari.log
        for option, value in (("--tos-res", "low" if low else "med"), *replace):
            argv[argv.index(option) + 1] = value
        if image:                                # --auto does not reach an image: EmuTOS's own autostart line does
            (drive / "EMUDESK.INF").write_bytes(f"#Z 01 {LAUNCHER_PATH}@\r\n".encode())
            argv += HardDiskImage(name, drive).media
        else:
            argv += ["--harddrive", str(drive), "--auto", LAUNCHER_PATH]
        self.symbols = smoke.c_symbols("release")
        self.session = HeadlessSession(argv, log_path=self.work / "hatari.log", fifo_path=self.work / "hatari.fifo",
                                       work_dir=self.work / "work")
        self.launcher = loaded_at(self.session, game / "AUTO" / "LAUNCHER.PRG", self.work)
        self.session.wait(SETTLE_SECONDS)
        self.runs = 0

    def judge(self, what, right, note=""):
        print(f"{self.name}: {what}: {'yes' if right else 'NO ' + str(note)}")
        if not right:
            self.problems.append(what)

    # ---- the launcher's breakpoints ----
    def snapshot(self, label):
        """arm a breakpoint at the launcher's label that keeps the machine's state; the file its last line writes"""
        done = self.session.work / f"{label}_done.bin"
        done.unlink(missing_ok=True)
        areas = {**AREAS, "vbl_slots": (int.from_bytes(self.session.savebin("queue.bin", *AREAS["vblqueue"]), "big"), VBL_SLOTS_BYTES)}
        saves = [f"savebin {self.session.work / f'{label}_{name}.bin'} ${at:x} ${size:x}" for name, (at, size) in areas.items()]
        self.session.arm(f"b pc = ${self.launcher + self.offsets['launcher_' + label]:x} :once :quiet "
                         + action_file(self.session.work, f"{label}.txt", "r", *saves, f"savebin {done} $0 $2"))
        return done

    def state(self, label):
        state = {name: (self.session.work / f"{label}_{name}.bin").read_bytes() for name in (*AREAS, "vbl_slots")}
        live = state.pop("mfp_enables")
        state.update({name: live[at:at + 1] for at, name in MFP_ENABLES.items()})
        return state

    def start(self):
        """the launcher's key: FULL.PRG loaded and running"""
        before = self.snapshot("before")
        self.after = self.snapshot("after")
        self.log_from = len(self.log())
        self.session.key(RETURN)
        self.wait_file(before, "starting FULL.PRG")
        self.before = self.state("before")
        self.base = smoke.wait_for_load(self.session, smoke.RELEASE_PRG)
        if self.base is None:
            raise StepFailed("FULL.PRG never appeared in RAM")
        self.runs += 1

    def log(self):
        return (self.work / "hatari.log").read_text(errors="replace")

    def wait_file(self, path, doing, key=None):
        if not smoke.press_until(self.session, key, [path], doing):
            self.session.screenshot(self.work / "failed.png")
            raise StepFailed(doing)

    def ended(self, how, key=None, resets=2):
        """the program back in the launcher, the machine as it was; the keyboard reset by the game's start and its exit"""
        if key is not None:                      # once: another would be the launcher's, and start the game again
            self.session.key(key)
        self.wait_file(self.after, f"back in the desktop after {how}")
        self.session.wait(SETTLE_SECONDS)
        self.session.screenshot(self.work / f"after_{self.runs}.png")
        after = self.state("after")
        wrong = [f"{name} {self.before[name].hex()} -> {after[name].hex()}" for name in after if after[name] != self.before[name]]
        self.judge(f"after {how}, the machine as it was", not wrong, wrong)
        registers = [line for line in self.log().splitlines() if "D7 " in line]
        words = registers[-1].replace("  ", " ").split()   # the after breakpoint's `r`: D4 .. D7
        d5, d6, d7 = (words[words.index(f"D{n}") + 1] for n in (5, 6, 7))
        self.judge("...its memory freed", d5 == d7, f"{d7} free before, {d5} after")
        self.judge("...ended without an error", int(d6, 16) == 0, d6)
        seen = self.log()[self.log_from:].count("IKBD_Cmd_Reset")
        self.judge("...the keyboard reset", seen == resets, f"{seen} resets")

    # ---- the game's steps ----
    def marker(self, symbol):
        return smoke.arm_marker(self.session, symbol, smoke.runtime(self.base, self.symbols[symbol]))

    def reach(self, symbol, doing, key=None):
        """`symbol` runs, after one press of `key`"""
        marker = self.marker(symbol)
        if key is not None:
            self.session.key(key)
        self.wait_file(marker, doing)
        self.session.wait(SETTLE_SECONDS)

    def poke(self, symbol, *values):
        self.session.poke(smoke.runtime(self.base, self.symbols[symbol]), *values)

    def value(self, symbol, size):
        return int.from_bytes(self.session.savebin("value.bin", smoke.runtime(self.base, self.symbols[symbol]), size), "big")

    def texts_on_stack(self):
        """the texts of the program its user stack points to now: refuse's arguments, while it waits for its key"""
        self.session.send("hatari-debug r")
        self.session.wait(KEY_SECONDS)
        stack = int(re.findall(r"USP\s+([0-9A-F]{8})", self.log())[-1], 16)
        ram = self.session.savebin("ram.bin", 0, RAM_BYTES)
        pointers = {int.from_bytes(ram[at:at + 4], "big") for at in range(stack, stack + STACK_BYTES, 2)}
        texts = {ram[at:at + TEXT_BYTES].split(b"\0")[0] for at in pointers if self.base <= at < RAM_BYTES}
        return sorted(text.decode("ascii") for text in texts if text and text.isascii())

    def shown_screen(self):
        return self.session.savebin("shown.bin", self.value("screen_front", 4), SCREEN_BYTES)

    def menu(self):
        self.reach("select_poll", "waiting for the main menu")

    def load(self):
        self.menu()
        self.reach("file_selector", "pressing F5 (load)", F5)
        self.session.key(F2)
        self.session.wait(KEY_SECONDS)
        self.reach("human_turn_loop", "loading PROBLEM2", RETURN)

    def photo(self, name):
        self.session.screenshot(self.work / f"{name}.png")

    def close(self):
        status = self.session.close()
        faults = smoke.program_faults(self.work / "hatari.log")
        self.judge("no fault", not faults and status == 0, faults or status)


# ---- the runs ----
def menu(run):
    run.start()
    run.menu()
    x, y = QUIT_FACE
    at = y * SCREEN_ROW_BYTES + x // 16 * 8
    planes = struct.unpack_from(">4H", run.shown_screen(), at)
    colour = sum((plane >> (15 - x % 16) & 1) << n for n, plane in enumerate(planes))
    run.judge("the quit button drawn", colour == QUIT_FACE_COLOUR, colour)
    run.session.key(ESC)
    run.ended("Esc in the menu")
    run.start()
    run.menu()
    x, y = QUIT_BUTTON
    run.poke("mouse_x", x >> 8, x & 0xff)
    run.poke("mouse_y", 0, y)
    run.poke("mouse_buttons", smoke.LEFT_BUTTON)
    run.session.wait(KEY_SECONDS)
    run.poke("mouse_buttons", 0)
    run.ended("the quit button")


def game(run):
    run.start()
    run.load()
    run.reach("ask_quit", "pressing K (quit)", K)
    run.photo("question")
    leaving = run.marker("desktop_leave")
    run.reach("handle_hotkeys", "answering N: the turn goes on", N)
    run.photo("turn_goes_on")
    run.judge("N does not quit", not leaving.exists())
    clock = run.value("turn_countdown", 4)
    run.session.wait(KEY_SECONDS)
    run.judge("the turn's clock runs again", run.value("turn_countdown", 4) < clock)
    run.judge("the pointer shown again", run.value("cursor_visible", 1) != 0)
    run.reach("ask_quit", "pressing K (quit) again", K)
    run.session.key(Y)
    run.ended("K and Y in a turn")
    run.start()
    run.menu()
    run.reach("start_music_sv", "the intro's music", F1)
    run.reach("player_setup_screen", "the set-up screen", RETURN)
    run.reach("ask_quit", "pressing Undo (quit)", UNDO)
    run.session.key(Y)
    run.ended("the intro, then Undo and Y in the set-up screen")


def ste(run):
    game(run)
    for what, address in STE_VIDEO.items():
        value = run.session.savebin("ste.bin", address, 1)[0]
        run.judge(f"the STE's {what} 0", value == 0, value)


def computer(run):
    run.start()
    run.load()
    turn = run.marker("computer_turn")
    run.poke("turn_countdown", 0, 0, 0, 2)
    run.wait_file(turn, "waiting for the computer's turn")
    asked, human = run.marker("ask_quit"), run.marker("human_turn_loop")
    deadline = time.monotonic() + smoke.STEP_DEADLINE_SECONDS
    while not run.value("quit_requested", 1):    # K, until the computer's turn has taken it
        if asked.exists() or human.exists() or time.monotonic() > deadline:
            raise StepFailed("K in the computer's turn not noted")
        run.session.key(K)
        run.session.wait(smoke.LOAD_POLL_SECONDS)
    run.wait_file(asked, "asked after the computer's turn")
    run.judge("asked before the next human turn", not human.exists())
    run.session.wait(SETTLE_SECONDS)
    run.photo("question")
    run.session.key(Y)
    run.ended("K in the computer's turn, and Y")


def function_at(symbols, name):
    """a symbol's address, also when GCC renamed the static function it specialised (name.isra.0, name.constprop.0)"""
    found = [at for symbol, at in symbols.items() if symbol == name or symbol.startswith(name + ".")]
    if len(found) != 1:
        raise StepFailed(f"{name}: {len(found)} symbols of that name")
    return found[0]


def scores(run):
    run.start()
    run.load()
    # both presses made by breakpoints, at once: the program ends with the fanfare still playing
    at = {name: smoke.runtime(run.base, function_at(run.symbols, name))
          for name in ("press_waited", "draw_scores", "desktop_leave", "last_key", "sample_playing")}
    playing = run.session.work / "playing.bin"
    playing.unlink(missing_ok=True)
    press, let_go = poke_byte(at["last_key"], RETURN), poke_byte(at["last_key"], 0)
    for name, once, *action in (("press_waited", "", press), ("draw_scores", ":once ", let_go),
                                ("desktop_leave", ":once ", f"savebin {playing} ${at['sample_playing']:x} $2", let_go)):
        run.session.arm(f"b pc = ${at[name]:x} {once}:quiet " + action_file(run.session.work, f"{name}.txt", *action))
    run.poke("turn_number", 0, LAST_TURN)
    end = run.marker("end_of_game")
    while not end.exists():                      # each human turn timed out, as smoke.py does
        run.session.require_alive("playing the last turn")
        run.poke("turn_countdown", 0, 0, 0, 2)
        run.session.wait(smoke.POLL_SECONDS)
        if run.session.started + smoke.PLAY_DEADLINE_SECONDS < time.monotonic():
            raise StepFailed("the last turn never ended")
    run.ended("the final scores")
    run.judge("the fanfare still playing at the exit", any(playing.read_bytes()))


def setup(run):
    run.start()
    run.menu()
    run.reach("player_setup_screen", "pressing F2 (new game)", F2)
    before = run.shown_screen()
    run.reach("ask_quit", "pressing Undo (quit)", UNDO)
    run.judge("the question shown", run.shown_screen() != before)
    run.photo("question")
    leaving = run.marker("desktop_leave")
    run.session.key(N)
    run.session.wait(SETTLE_SECONDS)
    run.photo("goes_on")
    run.judge("the screen back as it was", run.shown_screen() == before)
    run.judge("N does not quit", not leaving.exists())
    run.reach("ask_quit", "pressing Undo again", UNDO)
    run.session.key(Y)
    run.ended("Undo and Y in the set-up screen")


def refused(run, message):
    """the message, a key, the desktop: the game never reached its menu"""
    run.start()
    menu_drawn = run.marker("draw_main_menu")
    run.session.wait(SETTLE_SECONDS)
    run.photo("message")
    texts = run.texts_on_stack()
    run.judge(f"told: {message}", any(message in text for text in texts), texts)
    run.ended("the message", RETURN, resets=0)
    run.judge("the menu never drawn", not menu_drawn.exists())


RUNS = {"menu": (menu, {}), "image": (menu, {"image": True}), "game": (game, {}), "ste": (ste, {"low": True, "replace": [("--machine", "ste")]}),
        "computer": (computer, {}), "scores": (scores, {}), "setup": (setup, {}),
        "missing": (lambda run: refused(run, "CREDITS.PAK"), {"without": ["CREDITS.PAK"]}),
        "deployment": (lambda run: refused(run, "DEPLOI14.DEP"), {"without": ["DEPLOI14.DEP"]}),
        "mono": (lambda run: refused(run, "needs a colour monitor"), {"replace": [("--monitor", "mono")]}),
        "memory": (lambda run: refused(run, "Not enough memory"), {"replace": [("--memsize", "0")]})}


def play(name):
    script, options = RUNS[name]
    run = None
    try:
        run = Desktop(name, **options)
        script(run)
    except StepFailed as failure:
        print(f"{name}: FAILED {failure}")
        return False
    finally:
        if run:
            run.close()
    return not run.problems


def main():
    smoke.OUT = smoke.PROJECT / "out" / "desktop_check"
    chosen = sys.argv[1:] or list(RUNS)
    if any(name not in RUNS for name in chosen):
        raise SystemExit(f"usage: desktop_check.py [{' | '.join(RUNS)}]...")
    failed = [name for name in chosen if not play(name)]
    print("FAILED: " + ", ".join(failed) if failed else "all right")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
