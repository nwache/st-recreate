#!/usr/bin/env python3
"""The release FULL.PRG's saved games on a hard disk and on floppies, checked in Hatari (README "Fixes of the original").

    python3 atari/release/disk_check.py            # every run; exit status 0 = every step reached and judged right
    python3 atari/release/disk_check.py harddisk   # or acsi, floppy, protected, other_disk: some of them

HARD DISK (the game's files on C:, Hatari's folder drive), and ACSI, the same script on the image of a real hard disk
(one FAT16 partition, read by the TOS's own driver and file system; needs mtools). The original could not save there: it asked for the save
disk until the game disk was gone.
  1. the menu, F5: the file selector, no disk asked for; Backspace: the menu again (the original asked for ever); the
     menu makes no choice of its own then;
  2. F5, F2, Return: PROBLEM2 loaded, a human's turn;
  3. S: the selector, no disk asked for; F5 and a name typed: the file on C:, a whole saved game;
  4. a second boot, that file the only *.FUL: it loads, to a human's turn.
PROTECTED (the game disk write-protected in A:, the program started from the desktop in its folder GAME, the files in
  the root; needs mtools): PROBLEM2 loaded, S with a write-protected save disk in: WRITE ERROR, the game going on (the
  desktop's alert for a disk error never comes: src/desktop.c).
OTHER DISK (needs mtools): the program opened from a floppy without the game's files: their disk asked for again until
  it is in, then the menu; a second boot, Esc: back to TOS.
FLOPPY (a 720 KB game disk in A: booting its AUTO folder, two save disks; needs mtools):
  1. F5: the save disk asked for; swapped in, a key: the selector; Backspace: the game disk asked for (the menu's
     picture is on it); swapped in, a key: the menu;
     F5 again, the same swap; F1, Return, then the game disk asked for; swapped in, a key: PROBLEM2 loaded, a human's
     turn;
  2. S: the save disk asked for (the game's is in); swapped in, a key: the selector, a name typed: a whole saved game
     on that disk's image;
  3. the full disk put in, S: no disk asked for (the game's is out), the selector, a name typed: WRITE ERROR (the
     original called the cut file saved), and nothing of the file left on the disk.
"""
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
from hatari_headless import HeadlessSession, action_file, poke_byte                         # noqa: E402

ESC, BACKSPACE, S, F1, F2, F5, RETURN = 0x01, 0x0e, 0x1f, 0x3b, 0x3c, 0x3f, 0x1c
NAME_KEYS, SAVED_FILE = (0x23, 0x20), "HD.FUL"   # H and D, the same on every layout
GAME_FILE_BYTES = 7410                           # a saved game, as src/disk.c's GAME_FILE_PARTS add up
KEY_SECONDS = 1.0                                # between two keys of a dialog
SETTLE_SECONDS = 3.0                             # a dialog drawn, a file written
IMAGE_KB = 720
FREE_BYTES = 3000                                # left on the full disk: less than a saved game
CLUSTER_BYTES = 1024
MENU_FIRST_BUTTON = (40, 178)                    # a point of the menu's first button, outside the file selector
FLOPPY_LEFT_OUT = {"FULL.PRG", "EMBLEMES.TOS"}   # the program goes in AUTO; the release has the editor in it


class StepFailed(Exception):
    pass


def loaded_at(session, program, work):
    """the program's address once it is in RAM; the session closed when it never is, no run existing to close it"""
    try:
        base = smoke.wait_for_load(session, program)
        if base is None:
            session.screenshot(work / "failed.png")
            raise StepFailed(f"{Path(program).name} never appeared in RAM")
        return base
    except BaseException:
        session.close()
        raise


class Run:
    def __init__(self, name, media):
        self.name, self.work, self.problems = name, smoke.OUT / name, []
        self.work.mkdir(parents=True, exist_ok=True)
        self.symbols = smoke.c_symbols("release")
        self.session = HeadlessSession(smoke.hatari_command() + media, log_path=self.work / "hatari.log",
                                       fifo_path=self.work / "hatari.fifo", work_dir=self.work / "work")
        self.base = loaded_at(self.session, smoke.RELEASE_PRG, self.work)

    def marker(self, symbol):
        return smoke.arm_marker(self.session, symbol, smoke.runtime(self.base, self.symbols[symbol]))

    def step(self, key, symbol, doing, marker=None):
        """`key` pressed until `symbol` runs"""
        if not smoke.press_until(self.session, key, [marker or self.marker(symbol)], doing):
            self.session.screenshot(self.work / "failed.png")
            raise StepFailed(doing)
        self.session.wait(SETTLE_SECONDS)

    def once(self, key, symbol, doing):
        """...pressed once: a second press would reach what it opened"""
        marker = self.marker(symbol)
        self.session.key(key)
        self.step(None, symbol, doing, marker)

    def keys(self, *scancodes):
        for scancode in scancodes:
            self.session.key(scancode)
            self.session.wait(KEY_SECONDS)

    def insert(self, image):
        self.session.send(f"hatari-option --disk-a {image}")
        self.session.wait(SETTLE_SECONDS)

    def poke(self, symbol, *values):
        self.session.poke(smoke.runtime(self.base, self.symbols[symbol]), *values)

    def judge(self, what, right):
        print(f"{self.name}: {what}: {'yes' if right else 'NO'}")
        if not right:
            self.problems.append(what)

    def close(self):
        status = self.session.close()
        self.judge("no fault", not smoke.program_faults(self.work / "hatari.log") and status == 0)


def play(name, media, script, menu=True):
    """one boot, to the menu (or only loaded: `menu` 0), through `script`; what went wrong"""
    run = None
    try:
        run = Run(name, media)
        if menu:
            run.step(None, "select_poll", "waiting for the main menu")
        script(run)
    except StepFailed as failure:
        print(f"{name}: FAILED {failure}")
        return [str(failure)] + (run.problems if run else [])
    finally:
        if run:
            run.close()
    return run.problems


# ---- the hard disk ----
class Folder:
    """C: as a folder of the host"""
    def __init__(self, name):
        self.drive = smoke.stage_drive(name, smoke.RELEASE_PRG)
        self.media = ["--harddrive", str(self.drive)]

    def read(self, name):
        path = self.drive / name
        return path.read_bytes() if path.exists() else None

    def delete(self, name):
        (self.drive / name).unlink()


class HardDiskImage:
    """C: as the one FAT16 partition of an ACSI disk's image: 1 KB clusters, as any TOS reads them"""
    KB, SECTOR, FIRST_SECTOR, FAT16 = 16 * 1024, 512, 63, 0x06
    PARTITION_ENTRY, BOOT_MARK_AT = 446, 510             # in the first sector, the PC's partition table

    def __init__(self, name, folder=None):       # what it holds: `folder`'s, else smoke.py's drive
        need_mtools()
        folder, image = folder or smoke.stage_drive(name, smoke.RELEASE_PRG), smoke.OUT / name / "disk.img"
        sectors = self.KB * 1024 // self.SECTOR
        table = bytearray(self.SECTOR)
        struct.pack_into("<B3xB3xII", table, self.PARTITION_ENTRY, 0, self.FAT16, self.FIRST_SECTOR, sectors - self.FIRST_SECTOR)
        table[self.BOOT_MARK_AT:] = b"\x55\xaa"
        image.write_bytes(table + bytes((sectors - 1) * self.SECTOR))
        self.partition = f"{image}@@{self.FIRST_SECTOR * self.SECTOR}"
        mtools("mformat", "-i", self.partition, "-T", str(sectors - self.FIRST_SECTOR), "-h", "16", "-s", "63",
               "-H", str(self.FIRST_SECTOR), "-c", "2", "::")
        for path in sorted(folder.iterdir()):
            mtools("mcopy", "-s", "-i", self.partition, str(path), "::")
        self.media = ["--acsi", f"0={image}"]

    def read(self, name):
        return on_image(self.partition, name)

    def delete(self, name):
        mtools("mdel", "-i", self.partition, f"::{name}")


def harddisk(name="harddisk", medium=Folder):
    drive = medium(name)

    def save(run):
        prompt = run.marker("wait_for_press")
        run.once(F5, "file_selector", "pressing F5 (load)")
        # a click held through the cancel, over the menu's first button: nothing is chosen before it is let go, nor after
        choice, redrawn = run.marker("flash_menu_button"), run.marker("draw_main_menu")
        run.poke("mouse_x", 0, MENU_FIRST_BUTTON[0])
        run.poke("mouse_y", 0, MENU_FIRST_BUTTON[1])
        buttons = smoke.runtime(run.base, run.symbols["mouse_buttons"])   # down from the selector's end on: it waits for a held one
        run.session.arm(f"b pc = ${smoke.runtime(run.base, run.symbols['restore_dialog_screen']):x} :once :quiet "
                        + action_file(run.session.work, "held_click.txt", poke_byte(buttons, smoke.LEFT_BUTTON)))
        run.keys(BACKSPACE)
        run.session.wait(SETTLE_SECONDS)
        run.poke("mouse_buttons", 0)
        run.step(None, "draw_main_menu", "cancelling the load", redrawn)
        run.judge("the menu makes no choice after the cancel", not choice.exists())
        run.once(F5, "file_selector", "pressing F5 (load) again")
        run.keys(F2)
        run.once(RETURN, "human_turn_loop", "loading PROBLEM2")
        run.once(S, "file_selector", "pressing S (save)")
        run.judge("no disk asked for", not prompt.exists())
        run.keys(F5, *NAME_KEYS)
        run.once(RETURN, "redraw_board", "saving")
        run.session.screenshot(run.work / "saved.png")
        run.session.wait(SETTLE_SECONDS)
        saved = drive.read(SAVED_FILE)
        run.judge(f"{SAVED_FILE} whole", saved is not None and len(saved) == GAME_FILE_BYTES)

    def load(run):
        run.once(F5, "file_selector", "pressing F5 (load)")
        run.keys(F1)
        run.once(RETURN, "human_turn_loop", f"loading {SAVED_FILE}")
        run.session.screenshot(run.work / "loaded.png")

    problems = play(name, drive.media, save)
    if problems:
        return problems
    for problem in ("PROBLEM1.FUL", "PROBLEM2.FUL"):
        drive.delete(problem)
    return play(f"{name}_again", drive.media, load)


def acsi():
    return harddisk("acsi", HardDiskImage)


# ---- the floppies ----
def mtools(*command):
    return subprocess.run(command, check=True, capture_output=True, text=True).stdout


def need_mtools():
    if not shutil.which("mformat"):
        raise SystemExit("this run needs mtools")


def floppy_image(path, files):
    """a 720 KB disk holding `files`, {its name there: the host's file}"""
    path.unlink(missing_ok=True)
    mtools("mformat", "-C", "-f", str(IMAGE_KB), "-i", str(path), "::")
    for folder in sorted({name.split("/")[0] for name in files if "/" in name}):
        mtools("mmd", "-i", str(path), f"::{folder}")
    for name, source in files.items():
        mtools("mcopy", "-i", str(path), str(source), f"::{name}")
    return path


def bytes_free(image):
    last = mtools("mdir", "-i", str(image), "::").strip().splitlines()[-1]
    return int("".join(c for c in last if c.isdigit()))


def on_image(image, name):
    """the file's bytes on the image, None when it is not there"""
    found = subprocess.run(["mtype", "-i", str(image), f"::{name}"], capture_output=True)
    return found.stdout if found.returncode == 0 else None


def game_and_save_disks(name, program="AUTO/FULL.PRG"):
    """the run's folder, its two disks' images and a saved game's path"""
    need_mtools()
    work = smoke.OUT / name
    work.mkdir(parents=True, exist_ok=True)
    game_files = {p.name: p for p in sorted((smoke.PROJECT / "bin").iterdir()) if p.is_file() and p.name not in FLOPPY_LEFT_OUT}
    problem = game_files["PROBLEM2.FUL"]
    game = floppy_image(work / "game.st", {program: smoke.RELEASE_PRG, **game_files})
    return work, game, floppy_image(work / "saves.st", {"PROBLEM2.FUL": problem}), problem


def protected():
    _, game, saves, _ = game_and_save_disks("protected", "GAME/FULL.PRG")

    def script(run):
        run.once(F5, "wait_for_press", "pressing F5 (load): the save disk asked for")
        run.insert(saves)
        run.step(RETURN, "file_selector", "passing the save disk prompt")
        run.keys(F1)
        run.once(RETURN, "prompt_insert_disk", "the game disk asked for")
        run.insert(game)
        run.step(RETURN, "human_turn_loop", "loading PROBLEM2")
        run.once(S, "wait_for_press", "pressing S (save): the save disk asked for")
        run.insert(saves)
        run.step(RETURN, "file_selector", "passing the save disk prompt")
        run.keys(F5, *NAME_KEYS)
        run.once(RETURN, "show_message_wait", "saving on the write-protected disk: WRITE ERROR")
        run.session.screenshot(run.work / "write_error.png")
        back = run.marker("handle_hotkeys")
        run.poke("mouse_buttons", smoke.LEFT_BUTTON)
        run.session.wait(KEY_SECONDS)
        run.poke("mouse_buttons", 0)
        run.step(None, "handle_hotkeys", "the turn going on", back)
        run.insert(game)
        run.judge("nothing written", on_image(saves, SAVED_FILE) is None)

    return play("protected", ["--disk-a", str(game), "--protect-floppy", "on", "--auto", "A:\\GAME\\FULL.PRG"], script)


def other_disk():
    """the program on a disk of its own, opened from the desktop: the game's asked for until it is in, or Esc"""
    work, game, _, _ = game_and_save_disks("other_disk")
    program = floppy_image(work / "program.st", {"FULL.PRG": smoke.RELEASE_PRG})
    media = ["--disk-a", str(program), "--auto", "A:\\FULL.PRG"]

    def swap(run):
        menu = run.marker("select_poll")
        run.session.wait(SETTLE_SECONDS)
        run.session.screenshot(run.work / "asked.png")
        run.once(RETURN, "find_game_folder", "a key, the wrong disk still in")
        run.judge("the game does not start without its disk", not menu.exists())
        run.insert(game)
        run.step(RETURN, "select_poll", "a key, the game's disk in", menu)

    def escape(run):
        run.session.wait(SETTLE_SECONDS)
        run.once(ESC, "end_program", "Esc: back to TOS")

    return play("other_disk", media, swap, menu=False) + play("other_disk_esc", media, escape, menu=False)


def floppy():
    work, game, saves, problem = game_and_save_disks("floppy")
    filler = work / "filler"
    full = floppy_image(work / "full.st", {"PROBLEM2.FUL": problem})
    filler.write_bytes(bytes((bytes_free(full) - FREE_BYTES) // CLUSTER_BYTES * CLUSTER_BYTES))
    mtools("mcopy", "-i", str(full), str(filler), "::FILLER")

    def script(run):
        run.once(F5, "wait_for_press", "pressing F5 (load): the save disk asked for")
        run.insert(saves)
        run.step(RETURN, "file_selector", "passing the save disk prompt")
        run.once(BACKSPACE, "wait_for_press", "cancelling the load: the game disk asked for")
        run.insert(game)
        run.step(RETURN, "draw_main_menu", "passing the game disk prompt")
        run.session.screenshot(run.work / "menu_after_cancel.png")
        run.once(F5, "wait_for_press", "pressing F5 (load) again")
        run.insert(saves)
        run.step(RETURN, "file_selector", "passing the save disk prompt")
        run.keys(F1)
        run.once(RETURN, "prompt_insert_disk", "the game disk asked for")
        run.insert(game)
        run.step(RETURN, "human_turn_loop", "loading PROBLEM2")
        run.once(S, "wait_for_press", "pressing S (save): the save disk asked for")
        run.insert(saves)
        run.step(RETURN, "file_selector", "passing the save disk prompt")
        run.keys(F5, *NAME_KEYS)
        run.once(RETURN, "redraw_board", "saving")
        run.insert(full)                         # Hatari writes the ejected disk's image back
        saved = on_image(saves, SAVED_FILE)
        run.judge(f"{SAVED_FILE} whole on the save disk", saved is not None and len(saved) == GAME_FILE_BYTES)
        run.once(S, "file_selector", "pressing S (save) with the full disk in")
        run.keys(F5, *NAME_KEYS)
        run.once(RETURN, "show_message_wait", "saving on the full disk: WRITE ERROR")
        run.session.screenshot(run.work / "write_error.png")
        run.insert(saves)
        run.judge("nothing of the failed save left on the full disk", on_image(full, SAVED_FILE) is None)

    return play("floppy", ["--disk-a", str(game)], script)


def main():
    smoke.OUT = smoke.PROJECT / "out" / "disk_check"
    runs = {"harddisk": harddisk, "acsi": acsi, "floppy": floppy, "protected": protected, "other_disk": other_disk}
    chosen = sys.argv[1:] or list(runs)
    if any(name not in runs for name in chosen):
        raise SystemExit(f"usage: disk_check.py [{' | '.join(runs)}]...")
    failed = [name for name in chosen if runs[name]()]
    print("FAILED: " + ", ".join(failed) if failed else "all right")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
