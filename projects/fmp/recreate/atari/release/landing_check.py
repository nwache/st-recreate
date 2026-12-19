#!/usr/bin/env python3
"""Round 1 (the landing choice) in Hatari: a new game to its first human landing, then its edge scroll.

    python3 atari/release/landing_check.py [ste|st]             # default: ste

The release program at real speed: F2 (a new game), on the set-up screen keypad 4 (slot 1 a human), keypad 8 and 0
and 4 (slot 2 a computer) and Enter, Return past the game disk prompt; then Esc until human_choose_landing's loop
runs (Esc leaves the overview; the loop has no use for it -- a poked click would be a right-select, which the loop
takes as "land here"). It then holds the pointer at the right edge, then at the left,
and in each direction counts the VBLs a hex (as frame_bench.py does) and takes a screenshot every SHOT_EVERY_SECONDS
while the board moves: the pictures show whether the landing marker stayed under the pointer. No other harness reaches
round 1 (STATUS.md "The STE's hardware scroll", phase 4).

Not a pass/fail check beyond the program reaching the landing without a fault: the screenshots are looked at.
"""
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
import frame_bench                                                  # noqa: E402
from hatari_headless import HeadlessSession                         # noqa: E402

KEYPAD_4, KEYPAD_8, KEYPAD_0, ENTER, ESC = 0x6a, 0x68, 0x70, 0x72, 0x01
SETUP_KEYS = (KEYPAD_4, KEYPAD_8, KEYPAD_0, KEYPAD_4, ENTER)    # slot 1 a human, slot 2 a computer, done
KEY_GAP_SECONDS = 1.5
SHOT_EVERY_SECONDS = 0.25
SHOTS = 12
WORD = 2
# (direction, the edge it scrolls by, the view_row it ends at): frame_bench's right and left scrolls
SCROLLS = tuple((direction, edge, end) for direction, variable, _, end, edge, _ in frame_bench.SCROLLS
                if variable == "view_row")


def reach_landing(session, at):
    """F2, the set-up keys, the disk prompt, then Esc until the landing loop runs (its edge_scroll, once
    human_choose_landing has been entered: the overview waits for Esc, the descent comes before the loop)"""
    menu = smoke.arm_marker(session, "menu", at("select_poll"))
    if not smoke.press_until(session, None, [menu], "waiting for the main menu"):
        raise SystemExit("the main menu never came")
    session.wait(smoke.MENU_SETTLE_SECONDS)
    setup = smoke.arm_marker(session, "setup", at("player_setup_screen"))
    if not smoke.press_until(session, smoke.F2, [setup], "pressing F2 (a new game)"):
        raise SystemExit("F2 never brought the set-up screen")
    session.wait(smoke.MENU_SETTLE_SECONDS * 2)
    for key in SETUP_KEYS:
        session.key(key)
        session.wait(KEY_GAP_SECONDS)
    landing = smoke.arm_marker(session, "landing", at("human_choose_landing"))
    if not smoke.press_until(session, smoke.RETURN, [landing], "passing the game disk prompt"):
        raise SystemExit("the game never reached a human's landing")
    loop = smoke.arm_marker(session, "loop", at("edge_scroll"))
    if not smoke.press_until(session, ESC, [loop], "leaving the overview"):
        raise SystemExit("the landing loop never ran")


def scroll(session, at, work, direction, edge, end):
    """VBLs a hex along the view's rows toward `end` with the pointer at `edge`, screenshots on the way, and the hexes
    the rate was taken over (from the view's first step: none when that step reached `end`); None when the view was
    there already"""
    address = at("view_row")
    start = int.from_bytes(session.savebin("view.bin", address, WORD), "big")
    if start == end:
        return None
    first_value = session.work / "first_value.bin"
    first_value.unlink(missing_ok=True)
    leaves = f"(${address:x}).w > ${start:x}" if end > start else f"(${address:x}).w < ${start:x}"
    first = frame_bench.frclock_at(session, f"{direction}_first", leaves, f"savebin {first_value} ${address:x} ${WORD:x}")
    last = frame_bench.frclock_at(session, f"{direction}_last", f"(${address:x}).w = ${end:x}")
    frame_bench.point(session, at, edge)
    for shot in range(SHOTS):
        session.screenshot(work / f"{direction}_{shot:02}.png")
        frame_bench.point(session, at, edge)
        session.wait(SHOT_EVERY_SECONDS)
    a, b = frame_bench.wait_for(session, [first, last], time.monotonic() + frame_bench.SCROLL_DEADLINE_SECONDS,
                                f"scrolling {direction}", lambda: frame_bench.point(session, at, edge))
    frame_bench.point(session, at, frame_bench.BOARD_MIDDLE)
    session.wait(frame_bench.SETTLE_SECONDS)
    session.screenshot(work / f"{direction}_still.png")
    hexes = abs(end - int.from_bytes(first_value.read_bytes(), "big"))
    return ((b - a) / hexes if hexes else None), hexes


def main():
    machine = sys.argv[1] if len(sys.argv) == 2 else "ste"
    if len(sys.argv) > 2 or machine not in frame_bench.MACHINES:
        print(__doc__.split("\n\n")[1])
        return 1
    if not smoke.RELEASE_PRG.exists():
        print(f"no {smoke.RELEASE_PRG}: make release first")
        return 1
    smoke.OUT = smoke.PROJECT / "out" / "landing_check"
    work = smoke.OUT / machine
    drive = smoke.stage_drive(machine, smoke.RELEASE_PRG)
    argv = smoke.hatari_command(None) + ["--harddrive", str(drive)]
    argv[argv.index("--machine") + 1] = machine
    argv[argv.index("--fast-forward") + 1] = "off"
    log = work / "hatari.log"
    session = HeadlessSession(argv, log_path=log, fifo_path=work / "hatari.fifo", work_dir=work / "work")
    try:
        base = smoke.wait_for_load(session, smoke.RELEASE_PRG)
        if base is None:
            raise SystemExit(f"{smoke.RELEASE_PRG} never appeared in RAM")
        symbols = smoke.c_symbols("release")

        def at(symbol):
            return smoke.runtime(base, symbols[symbol])

        reach_landing(session, at)
        session.wait(frame_bench.SETTLE_SECONDS)
        session.screenshot(work / "landing.png")
        for direction, edge, end in SCROLLS:
            result = scroll(session, at, work, direction, edge, end)
            if result is None:
                print(f"{machine}: {direction}: already there", flush=True)
            elif result[0] is None:
                print(f"{machine}: {direction}: one step to the end, no rate", flush=True)
            else:
                print(f"{machine}: {direction}: {result[0]:.2f} VBLs a hex over {result[1]} hexes", flush=True)
    finally:
        session.close()
        faults = smoke.program_faults(log)       # also when a step timed out: a fault is the likelier cause
        if faults:
            print(f"{machine}: the program faulted: " + "; ".join(faults[:3]))
    if faults:
        return 1
    print(f"screenshots in {work}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
