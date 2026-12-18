#!/usr/bin/env python3
"""The terrain buffer draws the view the full redraw draws, and the smooth scroll's frames are the views they slide
between (include/map_buffer.h, include/smooth_scroll.h; STATUS.md "The terrain buffer", "The smooth scroll").

    python3 atari/release/scroll_check.py [--machine st|ste]     # exit status 0 = every check passed

A test build (release.py's --map-selftest, built here into out/scroll_check/build) runs, when a game starts
(game_main, once the tiles and maps are loaded), the self-test of src/map_buffer.c (its comment says what it draws).
The game started here is PROBLEM2, loaded as smoke.py loads it; once its board is set up, game_main runs the smooth
scroll's self-test (src/smooth_scroll.c, slide_selftest: its comment says what it draws).

Passing:
- every view checked (the walks' and the changes changed() must see), the buffer taken (else every view is the full
  redraw's and nothing is compared), 512 rows tall on the STE (its glide's pictures) and 256 on the ST;
- no history: the full redraw's view does not depend on the buffer's last contents (src/map_buffer.c's rebuild does
  not clear a strip on that ground);
- the buffer's two copies (pak_screen_buffer, the back screen) identical;
- outside the view's edge band (the outer hex rows and columns, drawn by the full redraw's clipped routine) no byte
  differs; in it at most EDGE_ALLOWANCE, the clipped routine's colour-0 difference on three tiles (a strip drawn wrong
  there would differ by hundreds);
- each walk's incremental view identical to a fresh one;
- the buffer at least MIN_SPEED_UP times as fast on the timed walk;
- the smooth scroll: every step's two ends (SLIDE_CASES frames) equal to the plain views, every frame between
  (SLIDE_PAIRS[machine]) equal to the same frame drawn from the step's other end; the offsets smooth_scroll drew for a
  step across and a step down the machine's (SLIDE_OFFSETS); on the STE windows done by the blitter (and each frame
  between equal to itself drawn with the window in C), on the ST none; on the STE the walk slower with the slide
  than without (the frames were drawn); on the ST no frame at all (its scroll is the original's jump).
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
           "map_selftest_edge_diff", "map_selftest_buffer_rows")
# the buffer's rows: the STE's glide needs the taller buffer for its pictures (include/map_buffer.h, map_buffer_rows)
BUFFER_ROWS = {"ste": 512, "st": 256}
LONG = 4
VIEWS = 3 * 2 * 40 + 5                  # the walks (maps x overlay x WALK_STEPS) and check_changes' views
EDGE_ALLOWANCE = 8                      # the walk is seeded: its count is 1 (tiles 17, 23, 89 on the edge)
MIN_SPEED_UP = 1.5                      # measured 2.0 (STATUS.md "The terrain buffer")
TIMED_STEPS = 100                       # src/map_buffer.c's
FIRST_WORDS = 7                         # map_selftest_first: map, overlay, col, row, offset, full, buffer
SCREEN_ROW_BYTES, GROUP_BYTES, PIXEL_GROUP = 160, 8, 16
SELFTEST_DONE, SELFTEST_NO_MEMORY = 1, 2
DONE_DEADLINE_SECONDS = 600.0
SLIDE_CASES = 2 * (3 + 8 * 4 + 3)       # slide_selftest: its views' steps on the board (corners 3, others 8), both ends
SLIDE_FIRST_LONGS = 6                   # slide_selftest_first: col, row, steps, kind | dx | dy, offset, frame << 8 | expected
SLIDE_PAIRS = {"ste": 2 * 38, "st": 0}     # the ST: no frame between (src/smooth_scroll.c, WITHOUT THE BLITTER)
SLIDE_OFFSETS = {                       # (frames, dx, dy, dx, dy) for the step across, then down (src/smooth_scroll.c)
    "ste": [[2, 11, 0, 21, 0], [2, 0, 8, 0, 16]],
    "st": [[0, 0, 0, 0, 0], [0, 0, 0, 0, 0]],
}
RECORD_LONGS = 5
SLIDE_WALK_STEPS = 5 * 10               # its timed walk
POLL_SECONDS = 2.0


def report_slide(slide, machine):
    """the smooth scroll's self-test (src/smooth_scroll.c): True when it passed"""
    if slide["done"] != SELFTEST_DONE:
        print("the smooth scroll's self-test " + ("had no memory" if slide["done"] == SELFTEST_NO_MEMORY else "never finished"))
        return False
    def signed(byte):
        return byte - 256 if byte > 127 else byte

    pairs = SLIDE_PAIRS[machine]
    offsets = [[n - (1 << 32) if n >= 1 << 31 else n for n in record] for record in slide["offsets"]]
    print(f"smooth scroll: {slide['cases']} frames at a step's ends (of {SLIDE_CASES}) against the plain views,"
          f" {slide['pairs']} frames between (of {pairs}) against the step's other end: {slide['diff']} bytes differ;"
          f" {slide['blits']} windows by the blitter, {slide['references']} frames against the window in C")
    print(f"  offsets drawn, across: {offsets[0]}, down: {offsets[1]} (expected {SLIDE_OFFSETS[machine]})")
    if slide["diff"]:
        col, row, steps, kind, offset, values = slide["first"]
        what = ("unshifted end", "whole step", "frame between", "frame between, window in C")[kind & 0xff]
        print(f"  first: from ({col}, {row}), step ({(steps >> 4) - 1}, {(steps & 15) - 1}), {what}"
              f" (dx {signed(kind >> 8 & 0xff)}, dy {signed(kind >> 16 & 0xff)}), screen byte {offset}"
              f" (row {offset // SCREEN_ROW_BYTES}), drawn {values >> 8:#04x}, expected {values & 0xff:#04x}")
    without, with_slide = slide["ticks"]
    print(f"a walk of {SLIDE_WALK_STEPS} steps: {without} ticks without the slide, {with_slide} with it")
    blits_right = (slide["blits"] > 0 and slide["references"] == pairs if machine == "ste"
                   else slide["blits"] == 0 and slide["references"] == 0)
    return (slide["cases"] == SLIDE_CASES and slide["pairs"] == pairs and slide["diff"] == 0 and blits_right
            and offsets == SLIDE_OFFSETS[machine] and (machine != "ste" or with_slide > without))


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
        views, diff, history, incremental, copies, taken, edge, rows = (long_at(name) for name in RESULTS)
        full_ticks, buffer_ticks = long_at("map_selftest_ticks", 0), long_at("map_selftest_ticks", 1)
        raw = session.savebin("first.bin", at("map_selftest_first"), 2 * FIRST_WORDS)
        first = [int.from_bytes(raw[n:n + 2], "big") for n in range(0, 2 * FIRST_WORDS, 2)]
        while not long_at("slide_selftest_done") and time.monotonic() < deadline:
            session.require_alive("waiting for the smooth scroll's self-test")
            session.wait(POLL_SECONDS)
        slide = {name: long_at(f"slide_selftest_{name}") for name in ("done", "cases", "pairs", "diff", "blits", "references")}
        slide["offsets"] = [[long_at("slide_selftest_offsets", k * RECORD_LONGS + n) for n in range(RECORD_LONGS)]
                            for k in (0, 1)]
        slide["first"] = [long_at("slide_selftest_first", n) for n in range(SLIDE_FIRST_LONGS)]
        slide["ticks"] = [long_at("slide_selftest_ticks", n) for n in (0, 1)]
        session.screenshot(work / "after.png")
    finally:
        session.close()
    if done != SELFTEST_DONE:
        print("the self-test " + ("had no memory for its screens" if done == SELFTEST_NO_MEMORY else "never finished"))
        return 1
    print(f"{machine}: {views} views checked (of {VIEWS}), the buffer {'taken' if taken else 'NOT taken'}, {rows} rows"
          f" (want {BUFFER_ROWS[machine]}); {history}"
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
    slide_passed = report_slide(slide, machine)
    passed = (slide_passed and views == VIEWS and taken and rows == BUFFER_ROWS[machine] and history == 0 and copies == 0
              and diff == 0 and edge <= EDGE_ALLOWANCE
              and incremental == 0 and speed_up >= MIN_SPEED_UP)
    return 0 if passed else 1

if __name__ == "__main__":
    sys.exit(main())
