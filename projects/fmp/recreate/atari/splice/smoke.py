#!/usr/bin/env python3
"""Boot the spliced FULL.PRG in Hatari and play it into a computer turn, beside the original.

    python3 atari/splice/smoke.py              # both programs; exit status 0 = every check passed
    python3 atari/splice/smoke.py --side spliced
    python3 atari/splice/smoke.py --side standalone   # the standalone build (atari/standalone/), same script

THE MACHINE: an ST with EmuTOS (Hatari's own ROM) and 1 MB (a 512 KB EmuTOS machine runs out of memory in
game_main before the game starts; a real 520 ST run needs an original TOS ROM). FULL.PRG runs from AUTO\\ on a
GEMDOS drive C: holding the game's files. The programs built from the C have no copy protection and drive A: stays
empty. The original still checks track 79 of drive A: through the FDC, so its run has the original .stx there
(the one image in the folder that holds the repository). That is the drop-in claim being tested: the new FULL.PRG
in place of the old, same files, no original disk needed.

THE SCRIPT, identical for every program (the original, the spliced one, the standalone one):
  1. boot; find FULL.PRG in RAM (locate_by_signature), and read the six bytes at every spliced entry:
     `jmp <stub>` in the programs built from the C, the original's own six bytes in the original; and 16 bytes of
     the first function's body, the ILLEGAL fill in the standalone program only. That is what proves WHICH
     program ran;
  2. main menu: F5 (load), Return past "insert save game disk"; in the file selector, a poked mouse
     click on no button, repeated until find_rect_at runs (and finds nothing), then F2 picks PROBLEM2 and Return
     loads it. Each step waits for a breakpoint marker (main_menu, a disk prompt, file_selector) and
     re-presses its key until it arrives -- the clock decides nothing;
  3. game_main allocates the computer players' buffers, and they must still be there after the load (the
     original's own copy check passes on its disk; the C has none);
  4. every human turn is timed out by poking its countdown (0x2ae30, one long counted down by the
     timer-C handler; 2 = two ticks left), so the computer players play their turns, until a
     computer turn has handed back to a human AND every REQUIRED function has run (or the deadline).

WHAT IS JUDGED, per program: the buffer pointers; that a computer turn ran (computer_turn's
entry) and the game came back to a human turn after it; which spliced functions were entered: their original
entries in the original run, their C functions in the spliced one (every function there is C calling C, so no
original entry or stub runs), which is the proof that the C ran on the 68000. No
exception (bus / address error, illegal instruction, privilege violation) with a PC outside the ROM
(EmuTOS's own hardware probing at boot faults inside the ROM and is not the program's); Hatari's exit
status.

The C's RESULTS are not compared here: two emulator runs driven through a FIFO in wall-clock time are
not cycle-identical, and the game's random numbers follow the clock. Equal results on equal inputs is
test_splice.py's claim, on the Musashi core. This run's claim is that the drop-in boots, loads a game
and plays computer turns through the C without a fault.
"""
import argparse
import shutil
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parents[1]
PROJECT = RECREATE.parent
REPO = PROJECT.parents[1]
sys.path.insert(0, str(REPO / "tools"))
sys.path.insert(0, str(HERE))

from hatari_headless import HATARI, HeadlessSession, action_file, locate_by_signature, log_faults   # noqa: E402
import splice                                                       # noqa: E402
sys.path.insert(0, str(HERE.parent / "standalone"))
import standalone                                                   # noqa: E402
sys.path.insert(0, str(HERE.parent / "release"))
import release                                                      # noqa: E402

ORIGINAL_PRG = PROJECT / "bin" / "FULL.PRG"
SPLICED_PRG = RECREATE / "build" / "splice" / "FULL.PRG"
STANDALONE_PRG = standalone.BUILD / "FULL.PRG"
RELEASE_PRG = release.BUILD / "FULL.PRG"
# {side: (program, its ELF, the ELF's section)} for the three built from the C
BUILT = {"spliced": (SPLICED_PRG, SPLICED_PRG.with_name("splice.elf"), ".splice"),
         "standalone": (STANDALONE_PRG, standalone.BUILD / "standalone.elf", standalone.SECTION),
         "release": (RELEASE_PRG, release.BUILD / "release.elf", release.SECTION)}
# the release program keeps none of the original's addresses: the globals below are its symbols there, and it has no
# entries holding a jmp nor any gone code to read (atari/release/)
RELOCATED = {"release"}
# in the standalone program the original's code is gone: these bytes, just past the first function's jmp, are fill
# (begin_unit_list_view's body; anything below the original's DATA that the window keeps is no function body)
GONE_CODE_AT, GONE_CODE_BYTES = min(f.entry for f in splice.SPLICES if f.entry > splice.GHIDRA_TEXT) + splice.JMP_BYTES, 16
# the original's disk, for its own copy check: the one .stx in the folder that holds the repository (main() refuses
# none or several, rather than boot the wrong disk)
STX_FOUND = sorted(REPO.parent.glob("*.stx"))
STX = STX_FOUND[0] if len(STX_FOUND) == 1 else None
TOS_ROM = Path("/usr/share/hatari/tos.img")       # EmuTOS, shipped with Hatari
MEMSIZE_MB = 1                                    # see the docstring: 512 KB is too small under EmuTOS
ST_RAM_BYTES = MEMSIZE_MB * 1024 * 1024
OUT = PROJECT / "out" / "splice_smoke"
GHIDRA_TEXT = splice.GHIDRA_TEXT

# scancodes
F2, F5, RETURN = 0x3c, 0x3f, 0x1c
# globals the script pokes or watches (names.txt): GLOBALS names them for the release program's symbols
AI_HEX_SCORES, AI_COMMANDS = 0x2ac76, 0x2ac8a     # the computer players' buffer pointers, players 1..4
PLAYERS = range(1, 5)
POINTER_BYTES = 4
TURN_COUNTDOWN = 0x2ae30
MOUSE_BUTTONS, MOUSE_X, MOUSE_Y = 0x2a19c, 0x2a1ac, 0x2a1ae
LEFT_BUTTON = 2                       # the value file_selector tests (mouse_buttons == 2)
GLOBALS = {AI_HEX_SCORES: "ai_hex_scores", AI_COMMANDS: "ai_commands", TURN_COUNTDOWN: "turn_countdown",
           MOUSE_BUTTONS: "mouse_buttons", MOUSE_X: "mouse_x", MOUSE_Y: "mouse_y"}
COMPUTER_TURN, HUMAN_TURN_LOOP = 0x1ecf4, 0x11c72
MAIN_MENU_LOOP, FILE_SELECTOR = 0x1168e, 0x1e55e    # main_menu's key poll, re-entered every pass: a marker armed
                                                   # late still fires (main_menu's own entry runs only once)
DISK_PROMPTS = (0x1d274, 0x1d29e, 0x1d2d0)    # prompt_save_disk / _game_disk / _insert_disk: F5 was taken

# timings (emulated time runs at fast-forward; these are wall-clock)
LOAD_DEADLINE_SECONDS = 120.0         # for FULL.PRG to appear in RAM
LOAD_POLL_SECONDS = 0.5
MENU_SETTLE_SECONDS = 2.0             # after main_menu's entry, for its first frame
STEP_DEADLINE_SECONDS = 90.0          # for each menu step's marker
PRESS_EVERY_SECONDS = 4.0             # a key re-pressed until the step's marker arrives
CLICK_HOLD_SECONDS = 1.0
LOADED_SECONDS = 30.0
PLAY_DEADLINE_SECONDS = 600.0
POKE_EVERY_SECONDS = 30.0
POLL_SECONDS = 5.0
ROM_START = 0xe00000                  # EmuTOS; a fault whose PC is at or above this is TOS's own probing

# the spliced functions this scenario must reach (find_rect_at through the poked click, the four command-
# list / path functions in the computer's turns, draw_sprite for every sprite on the board)
REQUIRED = {"find_rect_at", "find_ai_command", "append_ai_command", "drop_first_ai_command", "trace_path", "draw_sprite",
            "xbios_vsync",   # a TOS binding: every Vsync the game waits on runs tos_trap.S on real TOS
            "blink_turn_marker",  # the computer's turn marker, once a second from the Timer C interrupt (batch 90);
                                  # fill_rect, required here before, is now reached from its C, past fill_rect's stub
            "mouse_cursor_vbl",  # the cursor, drawn from the VBL interrupt (batch 50)
            "computer_view_update"}  # the overview each computer turn: draw_overview (batch 31) and swap_screens'
                                     # trap #5 are called from its C now (batch 38), past their stubs


def stage_drive(side, prg):
    """C:\\ = the game's files, with the program under test as AUTO\\FULL.PRG."""
    drive = OUT / side / "drive"
    if drive.exists():
        shutil.rmtree(drive)
    (drive / "AUTO").mkdir(parents=True)
    for path in (PROJECT / "bin").iterdir():
        if path.is_file() and path.name != "FULL.PRG":
            shutil.copy2(path, drive / path.name)
    shutil.copy2(prg, drive / "AUTO" / "FULL.PRG")
    return drive


def runtime(base, ghidra):
    return base + ghidra - GHIDRA_TEXT


def global_at(base, ghidra, symbols=None):
    """a global's runtime address: the original's, or (symbols: the release program's) its symbol's"""
    return runtime(base, symbols[GLOBALS[ghidra]] if symbols else ghidra)


# THE MARKERS IN THE SPLICED RUN. Every function the program reaches is C calling C, so no original entry (nor its
# stub, which only original callers jump to) runs: a marker there would never fire. The spliced run's markers sit on
# the C functions themselves, at their link addresses (Ghidra addresses, relocated with the program like the rest).
# main_menu's C runs its entry once, before a marker armed after the load can see it, and its loop is inlined:
# select_poll is what the loop calls every pass (and nothing before the menu does)
C_FOR = {MAIN_MENU_LOOP: "select_poll", FILE_SELECTOR: "file_selector", COMPUTER_TURN: "computer_turn",
         HUMAN_TURN_LOOP: "human_turn_loop", **dict(zip(DISK_PROMPTS, ("prompt_save_disk", "prompt_game_disk",
                                                                         "prompt_insert_disk")))}


def hatari_command(disk=None):
    """The Hatari command line except `--cmd-fifo` (the session adds it): the quit confirmation, the status bar and
    the drive LED off; `disk` in drive A:, write-protected, when one is given"""
    argv = [HATARI, "--log-level", "info", "--sound", "off", "--fast-forward", "on",
            "--tos", str(TOS_ROM), "--machine", "st", "--memsize", str(MEMSIZE_MB),
            "--monitor", "rgb", "--tos-res", "low",
            "--confirm-quit", "off", "--statusbar", "off", "--drive-led", "off"]
    return argv + (["--disk-a", str(disk), "--protect-floppy", "on"] if disk else [])


def wait_for_load(session, prg):
    """the TEXT's runtime address once `prg` is in RAM (found by its signature), or None at the deadline"""
    deadline = time.monotonic() + LOAD_DEADLINE_SECONDS
    while time.monotonic() < deadline:
        base = locate_by_signature(session.savebin("ram.bin", 0, ST_RAM_BYTES), prg)
        if base is not None:
            return base
        session.wait(LOAD_POLL_SECONDS)
    return None


def player_pointers(session, base, symbols=None):
    """players 1..4's two buffer pointers, as the program holds them"""
    def array(ghidra):
        raw = session.savebin(f"ptr_{ghidra:x}.bin", global_at(base, ghidra, symbols), (max(PLAYERS) + 1) * POINTER_BYTES)
        return [struct.unpack_from(">I", raw, p * POINTER_BYTES)[0] for p in PLAYERS]
    return array(AI_HEX_SCORES) + array(AI_COMMANDS)


def c_symbols(side):
    _, elf, section = BUILT[side]
    return splice.read_elf(elf, section)[3]


def marker_pc(base, ghidra, spliced, symbols):
    """where a marker for the original routine at `ghidra` goes: there in the original, at its C in the spliced run"""
    if not spliced:
        return runtime(base, ghidra)
    item = next((f for f in splice.SPLICES if f.entry == ghidra), None)
    return runtime(base, symbols[C_FOR.get(ghidra) or splice.c_symbol(item)])


ORIGINAL = splice.load_prg(ORIGINAL_PRG)
FIXUP_BYTES = 4


def loaded_original(base, at, length):
    """The original's bytes at image offset `at` as GEMDOS leaves them: each fixup's longword plus the TEXT
    base. An entry that opens on an absolute operand (`movea.l $abs.l,a0`: get_pixel, the sample player)
    holds a fixup inside the six bytes the splice's jmp covers."""
    raw = bytearray(ORIGINAL["body"][at:at + length + FIXUP_BYTES])
    for fixup in ORIGINAL["fixups"]:
        if at <= fixup < at + length:
            offset = fixup - at
            value = (int.from_bytes(raw[offset:offset + FIXUP_BYTES], "big") + base) & 0xffffffff
            raw[offset:offset + FIXUP_BYTES] = value.to_bytes(FIXUP_BYTES, "big")
    return bytes(raw[:length])


def entry_bytes(session, base):
    """What the loaded program holds at every spliced entry: ('jmp', target), or ('original', None) when the
    six bytes are the original's own, relocated."""
    found = {}
    for item in splice.SPLICES:
        raw = session.savebin(f"entry_{item.name}.bin", runtime(base, item.entry), splice.JMP_BYTES)
        opcode, operand = int.from_bytes(raw[:2], "big"), int.from_bytes(raw[2:], "big")
        at = item.entry - GHIDRA_TEXT
        # the original's own bytes first: its _start is itself a `jmp crt0`
        found[item.name] = ("original", None) if raw == loaded_original(base, at, splice.JMP_BYTES) else \
            ("jmp", operand) if opcode == splice.JMP_ABS_L else ("?", opcode)
    return found


def arm_marker(session, name, pc):
    marker = session.work / f"hit_{name}.bin"
    marker.unlink(missing_ok=True)
    session.arm(f"b pc = ${pc:x} :once :quiet " + action_file(session.work, f"{name}.txt", f"savebin {marker} $0 $2"))
    return marker


def press_until(session, scancode, markers, doing):
    """Press `scancode` every PRESS_EVERY_SECONDS until one of the markers exists; True when one did.

    The menu steps wait on breakpoints in the game, not on the clock: a slower build (or a busy host)
    then costs a retry, not a lost key that sends the script down another menu path."""
    deadline, next_press = time.monotonic() + STEP_DEADLINE_SECONDS, 0.0
    while time.monotonic() < deadline:
        if any(marker.exists() for marker in markers):
            return True
        session.require_alive(doing)
        if scancode is not None and time.monotonic() >= next_press:
            session.key(scancode)
            next_press = time.monotonic() + PRESS_EVERY_SECONDS
        session.wait(LOAD_POLL_SECONDS)
    return False


def click_nothing(session, base, marker, symbols=None):
    """A left click at the top-left corner, where the file selector has no button, repeated until `marker`
    (find_rect_at's) exists or the step's deadline passes: one poked click can fall between the selector's
    polls. True when the marker arrived."""
    deadline = time.monotonic() + STEP_DEADLINE_SECONDS
    while time.monotonic() < deadline:
        session.poke(global_at(base, MOUSE_X, symbols), 0, 0)
        session.poke(global_at(base, MOUSE_Y, symbols), 0, 0)
        session.poke(global_at(base, MOUSE_BUTTONS, symbols), LEFT_BUTTON)
        session.wait(CLICK_HOLD_SECONDS)
        session.poke(global_at(base, MOUSE_BUTTONS, symbols), 0)
        if marker.exists():
            return True
        session.require_alive("clicking in the file selector")
        session.wait(PRESS_EVERY_SECONDS)
    return False


# Exceptions Hatari logs with the faulting PC: EmuTOS's boot-time hardware probing raises bus errors
# INSIDE the ROM, which are TOS's own; any of these with a PC in RAM is the program's.
EXCEPTION_MARKERS = ("Bus Error", "Address Error", "Illegal instruction", "Privilege violation")


def program_faults(log_path):
    """Exceptions whose PC is outside the ROM, plus the shared fatal markers."""
    faults = list(log_faults(log_path))
    for line in Path(log_path).read_text(errors="replace").splitlines():
        if any(marker in line for marker in EXCEPTION_MARKERS) and "PC=$" in line:
            pc = int(line.split("PC=$")[1].split()[0], 16)
            if pc < ROM_START:
                faults.append(line.strip())
    return faults


def run(side, prg, spliced):
    """Drive one program through the script. Returns the facts the judge needs."""
    work = OUT / side
    drive = stage_drive(side, prg)
    log_path = work / "hatari.log"
    argv = hatari_command(None if spliced else STX) + ["--harddrive", str(drive)]
    session = HeadlessSession(argv, log_path=log_path, fifo_path=work / "hatari.fifo", work_dir=work / "work")
    facts = {"base": None, "pointers": [], "entries": {}, "hits": set(),
             "menu_steps": [],
             "computer_turn": False, "back_to_human": False}
    try:
        base = facts["base"] = wait_for_load(session, prg)
        if base is None:
            return facts
        symbols = c_symbols(side) if spliced else {}
        relocated = symbols if side in RELOCATED else None
        if not relocated:
            facts["entries"] = entry_bytes(session, base)
            facts["gone_code"] = session.savebin("gone_code.bin", runtime(base, GONE_CODE_AT), GONE_CODE_BYTES)
        menu = arm_marker(session, "main_menu", marker_pc(base, MAIN_MENU_LOOP, spliced, symbols))
        prompts = [arm_marker(session, f"prompt_{p:x}", marker_pc(base, p, spliced, symbols)) for p in DISK_PROMPTS]
        selector = arm_marker(session, "file_selector", marker_pc(base, FILE_SELECTOR, spliced, symbols))
        # markers only for the functions the scenario must reach: with one per spliced entry and stub (~260 for
        # the 126-function build) no marker armed after the menu's ever fired, though the game played on
        watched_entries = [item for item in splice.SPLICES if item.name in REQUIRED]
        markers = {item.name: arm_marker(session, item.name, marker_pc(base, item.entry, spliced, symbols))
                   for item in watched_entries}
        computer = arm_marker(session, "computer_turn", marker_pc(base, COMPUTER_TURN, spliced, symbols))

        facts["menu_steps"] = [press_until(session, None, [menu], "waiting for the main menu")]
        session.wait(MENU_SETTLE_SECONDS)
        facts["menu_steps"].append(press_until(session, F5, prompts + [selector], "pressing F5 (load)"))
        facts["menu_steps"].append(press_until(session, RETURN, [selector], "passing the disk prompt"))
        session.wait(MENU_SETTLE_SECONDS)
        click_marker = markers["find_rect_at"]
        facts["menu_steps"].append(click_nothing(session, base, click_marker, relocated))
        session.key(F2)
        session.key(RETURN)
        session.wait(LOADED_SECONDS)
        facts["pointers"] = player_pointers(session, base, relocated)
        session.screenshot(work / "loaded.png")

        human = None
        deadline, next_poke = time.monotonic() + PLAY_DEADLINE_SECONDS, 0.0
        watched = markers

        def all_required_ran():
            return all(watched[name].exists() for name in REQUIRED)

        while time.monotonic() < deadline and not (facts["back_to_human"] and all_required_ran()):
            session.require_alive("playing PROBLEM2")
            if time.monotonic() >= next_poke:
                session.poke(global_at(base, TURN_COUNTDOWN, relocated), 0, 0, 0, 2)
                next_poke = time.monotonic() + POKE_EVERY_SECONDS
            if computer.exists() and human is None:
                facts["computer_turn"] = True
                session.screenshot(work / "computer_turn.png")
                human = arm_marker(session, "human_after_computer", marker_pc(base, HUMAN_TURN_LOOP, spliced, symbols))
            if human is not None and human.exists():
                facts["back_to_human"] = True
            session.wait(POLL_SECONDS)
        facts["hits"] = {name for name, marker in markers.items() if marker.exists()}
        session.screenshot(work / "end.png")
    finally:
        facts["status"] = session.close()
        facts["faults"] = program_faults(log_path)
    return facts


def judge(side, facts, spliced):
    problems = []
    if facts["base"] is None:
        return [f"FULL.PRG never appeared in RAM within {LOAD_DEADLINE_SECONDS:.0f} s"]
    want = "jmp" if spliced else "original"
    wrong = {name: found for name, found in facts["entries"].items() if found[0] != want}
    if wrong:
        problems.append(f"entries not holding `{want}`: {wrong} -- the wrong program ran")
    fill = standalone.ILLEGAL.to_bytes(2, "big") * (GONE_CODE_BYTES // 2)
    if side not in RELOCATED and (facts.get("gone_code") == fill) != (side == "standalone"):
        problems.append(f"${GONE_CODE_AT:X} holds {facts.get('gone_code', b'').hex()}: "
                        + ("not the fill -- the original's code is there" if side == "standalone" else "the fill"))
    steps = ("the main menu", "the disk prompt after F5", "the file selector", "find_rect_at from the poked click")
    for step, reached in zip(steps, facts["menu_steps"]):
        if not reached:
            problems.append(f"never reached {step}")
    if not facts["pointers"] or not all(facts["pointers"]):
        problems.append(f"computer players' buffer pointers missing after the load: {[hex(p) for p in facts['pointers']]}")
    if not facts["computer_turn"]:
        problems.append("no computer turn started")
    elif not facts["back_to_human"]:
        problems.append("a computer turn started but the game never came back to a human turn")
    missing = REQUIRED - facts["hits"]
    if missing:
        problems.append(f"spliced functions never entered: {sorted(missing)}")
    problems += [f"fault: {line}" for line in facts["faults"]]
    if facts["status"] != 0:
        problems.append(f"Hatari exited with status {facts['status']}")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--side", choices=("original", "spliced", "standalone", "release", "both", "all"), default="both",
                        help="both: the original and the spliced program; all: the standalone and release ones too")
    options = parser.parse_args()
    sides = [("original", ORIGINAL_PRG, False), ("spliced", SPLICED_PRG, True), ("standalone", STANDALONE_PRG, True),
             ("release", RELEASE_PRG, True)]
    chosen = {"both": ("original", "spliced"), "all": ("original", "spliced", "standalone", "release")}.get(options.side,
                                                                                                         (options.side,))
    sides = [s for s in sides if s[0] in chosen]
    needed = [("TOS ROM", TOS_ROM), ("original (its files are staged)", ORIGINAL_PRG)]
    if "original" in chosen and STX is None:
        raise SystemExit(f"the original's run needs its disk for its copy check: exactly one .stx in {REPO.parent}, "
                         f"found {[p.name for p in STX_FOUND]}")
    needed += [(f"{side} program (run `make {'splice' if side == 'spliced' else side}`)", prg) for side, prg, built in sides if built]
    for what, path in needed:
        if not path.exists():
            raise SystemExit(f"missing {what}: {path}")
    failed = False
    for side, prg, is_spliced in sides:
        facts = run(side, prg, is_spliced)
        problems = judge(side, facts, is_spliced)
        where = f"TEXT at ${facts['base']:x}" if facts["base"] else "not loaded"
        print(f"{side}: {prg.name} {prg.stat().st_size} B, {where}; "
              f"computer turn {'yes' if facts['computer_turn'] else 'no'}, back to a human "
              f"{'yes' if facts['back_to_human'] else 'no'}; Hatari status {facts['status']}")
        print(f"   entered: {sorted(facts['hits'])}")
        if is_spliced:
            print("   (the spliced run's markers are on the C functions themselves)")
        for problem in problems:
            print(f"   FAIL: {problem}")
        print(f"   captures in {OUT / side}")
        failed |= bool(problems)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
