#!/usr/bin/env python3
"""The terrain buffer draws the view the full redraw draws (include/map_buffer.h, STATUS.md "The terrain buffer").

    python3 atari/release/scroll_check.py [--machine st|ste]     # exit status 0 = every check passed

A test build (release.py's --map-selftest, built here into out/scroll_check/build) runs, when a game starts
(game_main, once the tiles and maps are loaded), the self-test of src/map_buffer.c (its comment says what it draws).
The game started here is PROBLEM2, loaded as smoke.py loads it.

Passing:
- every view checked (the walks' and the changes changed() must see), the buffer taken (else every view is the full
  redraw's and nothing is compared);
- no history: the full redraw's view does not depend on the buffer's last contents (src/map_buffer.c's rebuild does
  not clear a strip on that ground);
- the buffer's two copies (pak_screen_buffer, the back screen) identical;
- outside the view's edge band (the outer hex rows and columns, drawn by the full redraw's clipped routine) no byte
  differs; in it at most EDGE_ALLOWANCE, the clipped routine's colour-0 difference on three tiles (a strip drawn wrong
  there would differ by hundreds);
- each walk's incremental view identical to a fresh one;
- the buffer at least MIN_SPEED_UP times as fast on the timed walk.
"""
import argparse
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
import splice                                                       # noqa: E402
import release                                                      # noqa: E402
import blit_bench                                                   # noqa: E402
from hatari_headless import HeadlessSession                         # noqa: E402

RESULTS = ("map_selftest_views", "map_selftest_diff", "map_selftest_history", "map_selftest_incremental_diff",
           "map_selftest_copies_diff", "map_selftest_buffer_taken",
           "map_selftest_edge_diff")
LONG = 4
VIEWS = 3 * 2 * 40 + 5                  # the walks (maps x overlay x WALK_STEPS) and check_changes' views
EDGE_ALLOWANCE = 8                      # the walk is seeded: its count is 1 (tiles 17, 23, 89 on the edge)
MIN_SPEED_UP = 1.5                      # measured 2.0 (STATUS.md "The terrain buffer")
TIMED_STEPS = 100                       # src/map_buffer.c's
FIRST_WORDS = 7                         # map_selftest_first: map, overlay, col, row, offset, full, buffer
SCREEN_ROW_BYTES, GROUP_BYTES, PIXEL_GROUP = 160, 8, 16
SELFTEST_DONE, SELFTEST_NO_MEMORY = 1, 2
DONE_DEADLINE_SECONDS = 600.0
POLL_SECONDS = 2.0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--machine", default="st", choices=("st", "ste"))
    machine = parser.parse_args().machine
    smoke.OUT = smoke.PROJECT / "out" / "scroll_check"
    build = smoke.OUT / "build"
    elf = release.compile_and_link(build, map_selftest=True)
    image, _ = release.build_prg(elf)
    prg = build / "FULL.PRG"
    prg.write_bytes(image)
    symbols = splice.read_elf(elf, release.SECTION)[3]
    drive = smoke.stage_drive(machine, prg)
    argv = smoke.hatari_command() + ["--harddrive", str(drive)]
    argv[argv.index("--machine") + 1] = machine
    work = smoke.OUT / machine
    session = HeadlessSession(argv, log_path=work / "hatari.log", fifo_path=work / "hatari.fifo", work_dir=work / "work")
    try:
        base = smoke.wait_for_load(session, prg)

        def at(symbol):
            return smoke.runtime(base, symbols[symbol])

        def long_at(symbol, index=0):
            return int.from_bytes(session.savebin(f"{symbol}.bin", at(symbol) + index * LONG, LONG), "big")

        menu = smoke.arm_marker(session, "menu", at("select_poll"))
        if not smoke.press_until(session, None, [menu], "waiting for the main menu"):
            raise SystemExit("the main menu never came")
        session.wait(smoke.MENU_SETTLE_SECONDS)
        blit_bench.load_problem2(session, at)
        deadline = time.monotonic() + DONE_DEADLINE_SECONDS
        while not long_at("map_selftest_done") and time.monotonic() < deadline:
            session.require_alive("waiting for the terrain buffer's self-test")
            session.wait(POLL_SECONDS)
        done = long_at("map_selftest_done")
        views, diff, history, incremental, copies, taken, edge = (long_at(name) for name in RESULTS)
        full_ticks, buffer_ticks = long_at("map_selftest_ticks", 0), long_at("map_selftest_ticks", 1)
        raw = session.savebin("first.bin", at("map_selftest_first"), 2 * FIRST_WORDS)
        first = [int.from_bytes(raw[n:n + 2], "big") for n in range(0, 2 * FIRST_WORDS, 2)]
        session.screenshot(work / "after.png")
    finally:
        session.close()
    if done != SELFTEST_DONE:
        print("the self-test " + ("had no memory for its screens" if done == SELFTEST_NO_MEMORY else "never finished"))
        return 1
    print(f"{machine}: {views} views checked (of {VIEWS}), the buffer {'taken' if taken else 'NOT taken'}; {history}"
          f" history bytes; the two copies {copies} bytes apart; outside the edge band {diff} bytes differ, in it {edge};"
          f" incremental against fresh: {incremental} bytes differ")
    if diff:
        m, overlay, col, row, offset, full, buffer = first
        print(f"  first: map {('normal', 'low', 'high')[m]}, overlay {overlay}, view ({col}, {row}), screen byte {offset}"
              f" (row {offset // SCREEN_ROW_BYTES}, x {offset % SCREEN_ROW_BYTES // GROUP_BYTES * PIXEL_GROUP}+),"
              f" full redraw {full:#04x}, buffer {buffer:#04x}")
    speed_up = full_ticks / buffer_ticks if buffer_ticks else 0
    print(f"the same walk of {TIMED_STEPS} views: full redraw {full_ticks} ticks, the buffer {buffer_ticks} ticks:"
          f" {speed_up:.2f} times as fast")
    passed = (views == VIEWS and taken and history == 0 and copies == 0 and diff == 0 and edge <= EDGE_ALLOWANCE
              and incremental == 0 and speed_up >= MIN_SPEED_UP)
    return 0 if passed else 1

if __name__ == "__main__":
    sys.exit(main())
