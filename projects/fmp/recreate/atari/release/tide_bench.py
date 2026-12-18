#!/usr/bin/env python3
"""The tide's dissolve against its sound, measured in Hatari: whether the board's dissolve ends with the sound.

    python3 atari/release/tide_bench.py [SIDE:MACHINE ...]      # default: release:st release:ste
                                                                # SIDE original or release, MACHINE st or ste

Each run boots the program at real speed and loads PROBLEM2 as frame_bench.py does; the game then plays on to its
first tide by itself (no input: the measured runs reached it so). _frclock (the VBL count) is saved
at dissolve_screen's entry, at its return (its first `rts`: the release build's paces are inlined or after it), and
when sample_playing falls to 0 -- the sample player's end, which on an STE is its DMA ring's refill reaching the end,
about three frames before the ear. The dissolve's VBLs and the sound's, both from the dissolve's start, are printed.

Not a pass/fail check: STATUS.md "The STE's hardware scroll", step 2c, gives the numbers (release: dissolve 539 and
sound 538 VBLs on the STE; on the ST, whose sound varies from run to run, 542 and 541, then 599 and 597; the
original's dissolve 427 and 439, ending before its sound).
"""
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
sys.path.insert(0, str(HERE))
import smoke                                                        # noqa: E402
import splice                                                       # noqa: E402
import frame_bench                                                  # noqa: E402
from hatari_headless import HeadlessSession, action_file            # noqa: E402

RELEASE_ELF = splice.RECREATE / "build" / "release" / "release.elf"
# the original's (names.txt): dissolve_screen, its rts, sample_playing
ORIGINAL_AT = {"dissolve_screen": 0x14bd8, "dissolve_rts": 0x14cb6, "sample_playing": 0x2ab8a}
DEADLINE_SECONDS = 900


def release_addresses(symbols):
    """the release program's dissolve_screen, its first rts, and sample_playing"""
    start = symbols["dissolve_screen"]
    listing = subprocess.run([splice.CROSS + "objdump", "-d", "--no-show-raw-insn", str(RELEASE_ELF),
                              f"--start-address=0x{start:x}"], capture_output=True, text=True, check=True).stdout
    rts = next(int(line.split(":")[0], 16) for line in listing.splitlines() if "\trts" in line)
    return {"dissolve_screen": start, "dissolve_rts": rts, "sample_playing": symbols["sample_playing"]}


def run(side, machine):
    smoke.OUT = smoke.PROJECT / "out" / "tide_bench"
    name = f"{side}_{machine}"
    work = smoke.OUT / name
    original = side == "original"
    prg = smoke.ORIGINAL_PRG if original else smoke.RELEASE_PRG
    drive = smoke.stage_drive(name, prg)
    argv = smoke.hatari_command(smoke.STX if original else None) + ["--harddrive", str(drive)]
    argv[argv.index("--machine") + 1] = machine
    session = HeadlessSession(argv, log_path=work / "hatari.log", fifo_path=work / "hatari.fifo", work_dir=work / "work")
    try:
        base = smoke.wait_for_load(session, prg)
        symbols = None if original else smoke.c_symbols("release")
        ours = ORIGINAL_AT if original else release_addresses(symbols)

        def at(name):
            if name in ours:
                return smoke.runtime(base, ours[name])
            return smoke.runtime(base, frame_bench.ORIGINAL_AT[name] if original else symbols[name])
        menu = smoke.arm_marker(session, "menu", at("select_poll"))
        smoke.press_until(session, None, [menu], "reaching the menu")
        session.wait(smoke.MENU_SETTLE_SECONDS)
        frame_bench.load_problem2(session, at, base, symbols)
        end_command, end_file = frame_bench.save_frclock(session, "sound_end")
        exit_command, exit_file = frame_bench.save_frclock(session, "dissolve_exit")
        enter_command, enter_file = frame_bench.save_frclock(session, "dissolve_enter")
        sound_end = f"b (${at('sample_playing'):x}).w = 0 :once :quiet " + action_file(session.work, "sound_end.txt",
                                                                                         end_command)
        dissolve_exit = f"b pc = ${at('dissolve_rts'):x} :once :quiet " + action_file(session.work, "exit.txt",
                                                                                      exit_command)
        session.arm(f"b pc = ${at('dissolve_screen'):x} :once :quiet "
                    + action_file(session.work, "enter.txt", enter_command, sound_end, dissolve_exit))
        enter, leave, sound = frame_bench.wait_for(session, [enter_file, exit_file, end_file],
                                                   time.monotonic() + DEADLINE_SECONDS, "the tide's dissolve")
    finally:
        session.close()
    print(f"{name:16} {leave - enter:10} {sound - enter:10}", flush=True)


def main():
    runs = [argument.split(":") for argument in sys.argv[1:]] or [["release", "st"], ["release", "ste"]]
    if any(len(r) != 2 or r[0] not in frame_bench.SIDES or r[1] not in frame_bench.MACHINES for r in runs):
        print(__doc__.split("\n\n")[1])
        return 1
    if not smoke.RELEASE_PRG.exists() and any(side == "release" for side, _ in runs):
        print(f"no {smoke.RELEASE_PRG}: make release first")
        return 1
    print(f"{'':16} {'dissolve':>10} {'sound':>10}   (VBLs from the dissolve's start; 50 a second)")
    for side, machine in runs:
        run(side, machine)
    return 0


if __name__ == "__main__":
    sys.exit(main())
