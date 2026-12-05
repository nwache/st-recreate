#!/usr/bin/env python3
"""Run the ORIGINAL FULL.PRG in headless Hatari and record what its copy-protection check decides.

    python3 projects/fmp/tools/protection_probe.py original   # the Pasti dump: expect PASS
    python3 projects/fmp/tools/protection_probe.py copy       # same FULL.PRG on a plain .st: expect FAIL
    python3 projects/fmp/tools/protection_probe.py --media IMAGE --expect pass|fail

This pins the BEHAVIOUR that recreate/atari/protection_target.c reproduces, on the original code.
(The spliced FULL.PRG, recreate/atari/splice/, runs the reconstruction on an ST; its smoke.py reuses
this probe's machine, verdict breakpoints and pointer read-back.)

THE MACHINE is an ST with EmuTOS (Hatari's own ROM), the image in drive A:, booting AUTO\\FULL.PRG from
it — the protection reads drive A: through the FDC regardless. It has 1 MB, NOT the 520 ST's 512 KB the
reconstruction targets: under EmuTOS a 512 KB machine runs out of memory before the check (measured —
game_main's per-player Malloc returns 0 and the buffer clear at $28E04 bus-errors writing address 0).
EmuTOS keeps more RAM for itself than TOS 1.0x does; a real 520 ST run needs an original TOS ROM.

THE VERDICT IS THE CHECK'S OWN D0, read by the debugger on the instruction after game_main's Supexec
returns ($10BC4): two breakpoints on that PC, one conditioned on D0 = 0 and one on D0 != 0, each
writing a marker file. Nothing about the screen is inferred. FULL.PRG's load address is FOUND in RAM
(hatari_headless.locate_by_signature), never assumed.

THE REACTION IS READ BACK TOO: a moment after the verdict, players 1..4's two buffer pointers
(ai_hex_scores / ai_commands, formerly player_buffer_378 / _100) must all be nonzero after a pass and all zero after a fail — game_main's
$10BCA..$10BF6 on the real machine, the slice recreate/src/protection.c reconstructs.

The run presses F2 (main menu: new game) until the verdict arrives. The verdict, the pointers, the
Hatari log and its exit status are all judged; a run that never reaches the check is a failure, not a
pass of either kind.
"""
import argparse
import re
import struct
import sys
import time
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[1]
REPO = PROJECT.parents[1]
sys.path.insert(0, str(REPO / "tools"))

from hatari_headless import (  # noqa: E402  (needs the path above)
    HATARI, HeadlessSession, action_file, locate_by_signature, log_faults)

MEDIA = {
    "original": (REPO.parent / "Full Metal Planète - Infogrames.stx", "pass"),
    "copy": (REPO.parent / "Full Metal Planete (1989)(HiTEC Software)[b2].st", "fail"),
}
PRG = PROJECT / "bin" / "FULL.PRG"
OUT_DIR = PROJECT / "out" / "protection_probe"
TOS_ROM = Path("/usr/share/hatari/tos.img")      # EmuTOS, shipped with Hatari

MEMSIZE_MB = 1                                   # see the module docstring: 512 KiB is too small under EmuTOS
ST_RAM_BYTES = MEMSIZE_MB * 1024 * 1024

GHIDRA_TEXT = 0x10000                            # names.txt addresses are TEXT offsets + this
AFTER_SUPEXEC = 0x10bc4                          # game_main: `addq.w #6,a7` after the check returns
PLAYER_BUFFER_378 = 0x2ac76
PLAYER_BUFFER_100 = 0x2ac8a
PLAYERS = range(1, 5)
POINTER_BYTES = 4

F2 = 0x3c                                        # main menu: new game
LOAD_DEADLINE_SECONDS = 120.0
VERDICT_DEADLINE_SECONDS = 120.0
PRESS_EVERY_SECONDS = 3.0
POLL_SECONDS = 0.5
REACTION_SETTLE_SECONDS = 2.0


def hatari_command(media):
    """The Hatari command line except `--cmd-fifo` (the session adds it). See boot_ghost.py for why
    the quit confirmation, the status bar and the drive LED are off."""
    return [HATARI, "--log-level", "info", "--sound", "off", "--fast-forward", "on",
            "--tos", str(TOS_ROM), "--machine", "st", "--memsize", str(MEMSIZE_MB),
            "--monitor", "rgb", "--tos-res", "low",
            "--confirm-quit", "off", "--statusbar", "off", "--drive-led", "off",
            "--disk-a", str(media), "--protect-floppy", "on"]


def wait_for_load(session, prg=PRG):
    deadline = time.monotonic() + LOAD_DEADLINE_SECONDS
    while time.monotonic() < deadline:
        base = locate_by_signature(session.savebin("ram.bin", 0, ST_RAM_BYTES), prg)
        if base is not None:
            return base
        session.wait(POLL_SECONDS)
    return None


def arm_verdict(session, base):
    """Two breakpoints on the PC after Supexec: each writes its own marker file. (pass, fail) paths."""
    pc = base + AFTER_SUPEXEC - GHIDRA_TEXT
    markers = {}
    for verdict, condition in (("pass", "d0 = 0"), ("fail", "d0 ! 0")):
        marker = session.work / f"verdict_{verdict}.bin"
        marker.unlink(missing_ok=True)
        clause = action_file(session.work, f"{verdict}.txt", f"savebin {marker} $0 $2")
        session.arm(f"b pc = ${pc:x} && {condition} :once :quiet {clause}")
        markers[verdict] = marker
    return markers


def wait_for_verdict(session, markers):
    deadline = time.monotonic() + VERDICT_DEADLINE_SECONDS
    next_press = 0.0
    while time.monotonic() < deadline:
        for verdict, marker in markers.items():
            if marker.exists():
                return verdict
        session.require_alive("waiting for the protection check")
        if time.monotonic() >= next_press:
            session.key(F2)
            next_press = time.monotonic() + PRESS_EVERY_SECONDS
        session.wait(POLL_SECONDS)
    return None


def player_pointers(session, base):
    def array(ghidra):
        at = base + ghidra - GHIDRA_TEXT
        raw = session.savebin(f"ptr_{ghidra:x}.bin", at, (max(PLAYERS) + 1) * POINTER_BYTES)
        return [struct.unpack_from(">I", raw, p * POINTER_BYTES)[0] for p in PLAYERS]
    return array(PLAYER_BUFFER_378) + array(PLAYER_BUFFER_100)


def judge(expect, verdict, pointers, status, log_path):
    problems = [f"Hatari logged: {line}" for line in log_faults(log_path)]
    if status != 0:
        problems.append(f"Hatari exited with status {status}")
    if verdict is None:
        problems.append("the check never ran (no breakpoint hit) — the game did not reach game_main")
        return problems
    if verdict != expect:
        problems.append(f"the check returned {verdict.upper()}, expected {expect.upper()}")
    cleared = [p == 0 for p in pointers]
    if verdict == "pass" and any(cleared):
        problems.append(f"PASS but buffer pointers were cleared: {[hex(p) for p in pointers]}")
    if verdict == "fail" and not all(cleared):
        problems.append(f"FAIL but buffer pointers survived: {[hex(p) for p in pointers]}")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("which", nargs="?", choices=sorted(MEDIA))
    parser.add_argument("--media", type=Path)
    parser.add_argument("--expect", choices=("pass", "fail"))
    args = parser.parse_args()
    if args.which:
        media, expect = MEDIA[args.which]
    elif args.media and args.expect:
        media, expect = args.media, args.expect
    else:
        parser.error("name a medium (original/copy) or give --media and --expect")
    for what, path in (("disk image", media), ("TOS ROM", TOS_ROM), ("FULL.PRG", PRG)):
        if not path.exists():
            raise SystemExit(f"missing {what} {path}")

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    slug = re.sub(r"[^A-Za-z0-9]+", "_", media.stem).strip("_")   # the debugger splits a path on spaces
    log_path = OUT_DIR / f"{slug}.log"
    session = HeadlessSession(hatari_command(media), log_path=log_path,
                              fifo_path=OUT_DIR / "hatari.fifo", work_dir=OUT_DIR / "work")
    base = verdict = None
    pointers = []
    try:
        base = wait_for_load(session)
        if base is not None:
            verdict = wait_for_verdict(session, arm_verdict(session, base))
            if verdict is not None:
                session.wait(REACTION_SETTLE_SECONDS)
                pointers = player_pointers(session, base)
                session.screenshot(OUT_DIR / f"{slug}.png")
    finally:
        status = session.close()

    where = "never loaded" if base is None else f"TEXT at ${base:x}"
    print(f"{media.name}: FULL.PRG {where}; check {verdict or 'not reached'}; "
          f"buffer pointers {[hex(p) for p in pointers]}; hatari exit status {status}")
    problems = judge(expect, verdict, pointers, status, log_path) if base is not None else \
        [f"FULL.PRG never appeared in RAM within {LOAD_DEADLINE_SECONDS:.0f} s"]
    for problem in problems:
        print(f"   FAIL: {problem}")
    if problems:
        return 1
    print(f"OK: the original check {'PASSES' if verdict == 'pass' else 'FAILS'} on {media.name}, "
          f"and game_main reacted as reconstructed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
