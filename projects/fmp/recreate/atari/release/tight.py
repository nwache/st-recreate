#!/usr/bin/env python3
"""Any of the Hatari checks with the game in less memory: what a 520 ST leaves it (STATUS.md "Room on a 520 ST").

    python3 atari/release/tight.py [ROOM] CHECK [its arguments]     # e.g. landing_check.py st; or intro

EmuTOS cannot run the game on a 512 KB machine (it takes more of it than an Atari TOS). So the machine keeps its 1 MB
and AUTO holds hog.S instead of the game: it takes all the free memory but ROOM bytes (default: a 520 ST's under TOS 1.04) and
runs the game, moved to the folder GAME, in the rest. The check then goes as ever. Added to its verdict: no Malloc of the
game's may have answered 0, since the original's code uses the block without a look. A breakpoint behind fmp_gemdos's trap
tells, and a second one that it sees the game's Mallocs at all (every run must have some).

`smoke` is smoke.py's (`smoke --side release`); `intro` is this file's own run, the moment the program holds most:
F1, the intro until its loop, then the set-up screen.
"""
import runpy
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
import splice                                                       # noqa: E402
from hatari_headless import HeadlessSession, action_file            # noqa: E402
from memory_check import RAM_520ST, TOS104_AUTO_START               # noqa: E402

F1 = 0x3b
GEMDOS_MALLOC = 0x48
INTRO_SECONDS = 25                               # the title risen and the loop's band scrolling
WATCHED = []                                     # each run's two files: written by any Malloc, and by one that answered 0
stage_drive, wait_for_load = smoke.stage_drive, smoke.wait_for_load


def hog(path, room):
    """hog.S as a GEMDOS program that leaves `room` bytes"""
    obj, raw = path.with_suffix(".o"), path.with_suffix(".bin")
    splice.run([splice.CROSS + "gcc", "-mcpu=68000", "-c", HERE / "hog.S", "-o", obj])
    splice.run([splice.CROSS + "objcopy", "-O", "binary", "-j", ".text", obj, raw])
    code = bytearray(raw.read_bytes())
    code += bytes(len(code) % 2)
    listing = subprocess.run([splice.CROSS + "nm", str(obj)], check=True, capture_output=True, text=True).stdout
    at = next(int(line.split()[0], 16) for line in listing.splitlines() if line.split()[-1] == "hog_room")
    struct.pack_into(">I", code, at, room)
    path.write_bytes(splice.PRG_HEADER.pack(splice.PRG_MAGIC, len(code), 0, 0, 0, 0, 0, 0) + code + bytes(4))
    for built in (obj, raw):
        built.unlink()


def tight_drive(room):
    def stage(side, prg):
        drive = stage_drive(side, prg)
        (drive / "GAME").mkdir()
        (drive / "AUTO" / "FULL.PRG").rename(drive / "GAME" / "FULL.PRG")
        hog(drive / "AUTO" / "HOG.PRG", room)
        return drive
    return stage


def watched_load(session, prg):
    """wait_for_load, then the breakpoints on the program's Mallocs; its symbols are `make release`'s, so no other program"""
    if prg != smoke.RELEASE_PRG:
        raise SystemExit(f"tight.py watches {smoke.RELEASE_PRG} alone, not {prg}")
    base = wait_for_load(session, prg)
    if base is not None:
        symbols = smoke.c_symbols("release")
        listing = subprocess.run([splice.CROSS + "objdump", "-d", "--no-show-raw-insn", str(smoke.BUILT["release"][1])],
                                 capture_output=True, text=True, check=True).stdout.splitlines()
        trap = next(n for n, line in enumerate(listing)
                    if line.rstrip().endswith("trap #1") and int(line.split(":")[0], 16) > symbols["fmp_gemdos"])
        after = smoke.runtime(base, int(listing[trap + 1].split(":")[0], 16))
        malloc = f"b pc = ${after:x} && (a7).w = ${GEMDOS_MALLOC:x}"
        WATCHED.append([session.work / name for name in ("malloc_seen.bin", "malloc_failed.bin")])
        for path, condition in zip(WATCHED[-1], ("", " && d0 = 0")):
            path.unlink(missing_ok=True)
            session.arm(f"{malloc}{condition} :once :quiet " + action_file(session.work, f"{path.stem}.txt", f"savebin {path} $0 $2"))
    return base


def intro():
    smoke.OUT = smoke.PROJECT / "out" / "tight"
    work = smoke.OUT / "intro"
    drive = smoke.stage_drive("intro", smoke.RELEASE_PRG)
    session = HeadlessSession(smoke.hatari_command() + ["--harddrive", str(drive), "--trace", "gemdos"], log_path=work / "hatari.log",
                              fifo_path=work / "hatari.fifo", work_dir=work / "work")
    try:
        base = smoke.wait_for_load(session, smoke.RELEASE_PRG)
        if base is None:
            raise SystemExit("the program never appeared in RAM")
        symbols = smoke.c_symbols("release")
        menu, playing, setup = (smoke.arm_marker(session, name, smoke.runtime(base, symbols[name]))
                                for name in ("select_poll", "start_music", "player_setup_screen"))
        if not smoke.press_until(session, None, [menu], "waiting for the main menu"):
            session.screenshot(work / "no_menu.png")
            raise SystemExit("the main menu never came (refused? no_menu.png)")
        session.wait(smoke.MENU_SETTLE_SECONDS)
        if not smoke.press_until(session, F1, [playing], "pressing F1 (the intro)"):
            raise SystemExit("the intro's music never started")
        session.wait(INTRO_SECONDS)
        session.screenshot(work / "intro.png")
        if not smoke.press_until(session, smoke.RETURN, [setup], "leaving the intro"):
            raise SystemExit("the set-up screen never came")
        session.wait(2 * smoke.MENU_SETTLE_SECONDS)
        session.screenshot(work / "setup.png")
    finally:
        session.close()
    faults = smoke.program_faults(work / "hatari.log")
    print("the intro, then the set-up screen: " + ("; ".join(faults[:3]) if faults else "no fault"))
    sys.exit(bool(faults))


OWN = {"intro": intro, "smoke": smoke.main}      # smoke.py's main from the module patched here


def main():
    arguments = sys.argv[1:]
    if not arguments or arguments[0].isdigit() and len(arguments) == 1:
        raise SystemExit(__doc__)
    room = int(arguments.pop(0)) if arguments[0].isdigit() else RAM_520ST - TOS104_AUTO_START
    check, sys.argv = arguments[0], arguments
    smoke.stage_drive, smoke.wait_for_load = tight_drive(room), watched_load
    print(f"the game in {room:,} bytes")
    status = 0
    try:
        if check in OWN:
            status = OWN[check]() or 0
        else:
            runpy.run_path(str(HERE / check), run_name="__main__")
    except SystemExit as end:
        status = end.code or 0
    unseen = [seen for seen, _ in WATCHED if not seen.exists()]
    failed = [zero for _, zero in WATCHED if zero.exists()]
    print(f"Mallocs that failed: {'some, in ' + str(failed[0]) if failed else 'none'}"
          f" ({len(WATCHED) - len(unseen)} of {len(WATCHED)} runs with Mallocs seen)")
    sys.exit(status or bool(failed or unseen) or not WATCHED)


if __name__ == "__main__":
    main()
