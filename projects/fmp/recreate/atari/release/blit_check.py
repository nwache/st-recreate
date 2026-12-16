#!/usr/bin/env python3
"""The blitter draws what the 68000 draws: the same scenes on an STE, the blitter on against off, compared byte for byte.

    python3 atari/release/blit_check.py      # exit status 0 = every scene identical

Musashi has no blitter, so the blitter's drawing cannot be checked against the original as the C is; it is checked
against the 68000's code, which is (include/ste.h, STATUS.md "The STE's blitter").

First the self-test: a test build (release.py's --ste-selftest, built here into out/blit_check/selftest) draws, at
start-up on an STE, the same sprites into two buffers with the blitter on and off -- every shift, one to three groups,
transparent and opaque, some across the window's edges -- and compares them (src/ste_blit.c, ste_selftest); its answer
is read from ste_selftest_result. The same build checks the smooth scroll's window: ste_blit_window against the same
shift in C, every first group of a wrapping 32-group source (every place of its seam) and every skew 0-15, then
full-height windows (ste_selftest_window_result, ste_selftest_windows: all WINDOWS compared, else the run fails).
Then two boots of the release build on an STE: the blitter on, as it starts; and off,
V pressed at the main menu. In each, the same deterministic scenes, and each time the screen shown (screen_front,
32,000 bytes) dumped:
  1. the player set-up screen (F2: select3.pak's picture copied to the back screen, the icons drawn, the screens
     swapped);
  2. the same after keypad 1 (an emblem picked: the screen redrawn).
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
import splice                                                       # noqa: E402
import release                                                      # noqa: E402
from hatari_headless import HeadlessSession                         # noqa: E402

KEY_V, KEYPAD_1 = 0x2f, 0x6d
SCREEN_BYTES = 32000
POINTER_BYTES = 4
REDRAW_SECONDS = 2.0


SELFTEST_IDENTICAL = 1                           # ste_selftest_result: 1 identical, 2 + offset of the first difference
BENCH_NAMES = ("40 full-screen copies", "324 map tiles (aligned)", "3000 16x16 sprites, aligned",
               "3000 16x16 sprites, shifted", "300 64x40 sprites, shifted", "300 32x32 sprites, shifted",
               "300 48x24 sprites, shifted", "300 32x32 sprites, aligned")   # src/ste_blit.c enum bench
BENCH_COUNT = len(BENCH_NAMES)
WINDOWS = 32 * 16 + 6 * 4                        # src/ste_blit.c's window_tests: every first group and skew, then the tall ones
WINDOW_REFUSED = 0xffffffff
SELFTEST_BLITS_MIN = 100                         # of draw_tests' sprites, those without a side clip (a shifted opaque one
                                                 # stays the 68000's)


def selftest():
    """the test build's answers: (sprites' result, its meaning), (the smooth scroll's windows' result, its meaning)"""
    build = smoke.OUT / "selftest" / "build"
    elf = release.compile_and_link(build, selftest=True)
    image, _ = release.build_prg(elf)
    prg = build / "FULL.PRG"
    prg.write_bytes(image)
    symbols = splice.read_elf(elf, release.SECTION)[3]
    drive = smoke.stage_drive("selftest", prg)
    argv = smoke.hatari_command() + ["--harddrive", str(drive)]
    argv[argv.index("--machine") + 1] = "ste"
    work = smoke.OUT / "selftest"
    session = HeadlessSession(argv, log_path=work / "hatari.log", fifo_path=work / "hatari.fifo", work_dir=work / "work")
    try:
        base = smoke.wait_for_load(session, prg)
        menu = smoke.arm_marker(session, "menu", smoke.runtime(base, symbols["select_poll"]))
        if not smoke.press_until(session, None, [menu], "waiting for the main menu (the self-test before it)"):
            return 0, "the main menu never came"
        result = int.from_bytes(session.savebin("result.bin", smoke.runtime(base, symbols["ste_selftest_result"]), 4), "big")
        blits = int.from_bytes(session.savebin("blits.bin", smoke.runtime(base, symbols["ste_selftest_blits"]), 4), "big")
        bench = session.savebin("bench.bin", smoke.runtime(base, symbols["ste_bench_ticks"]), BENCH_COUNT * 2 * 4)
        window = int.from_bytes(session.savebin("window.bin", smoke.runtime(base, symbols["ste_selftest_window_result"]), 4), "big")
        windows = int.from_bytes(session.savebin("windows.bin", smoke.runtime(base, symbols["ste_selftest_windows"]), 4), "big")
    finally:
        session.close()
    print("benchmark, 200 Hz ticks (the same drawing, before the game runs):")
    for number, name in enumerate(BENCH_NAMES):
        blitter, cpu = (int.from_bytes(bench[(2 * number + k) * 4:(2 * number + k + 1) * 4], "big") for k in (0, 1))
        ratio = f"{cpu / blitter:.2f} times as fast" if blitter else "-"
        print(f"  {name:38s} blitter {blitter:5d}, 68000 {cpu:5d}: {ratio}")
    window_meaning = {0: "not run", SELFTEST_IDENTICAL: "identical", WINDOW_REFUSED: "the blitter refused a window"}.get(
        window, f"DIFFERENT from byte {window - 2} (window {windows})")
    window_answer = (window if windows == WINDOWS else 0, f"{window_meaning}, {windows} of {WINDOWS} windows compared")
    meaning = {0: "not run", SELFTEST_IDENTICAL: "identical"}.get(result, f"DIFFERENT from byte {result - 2}")
    if blits < SELFTEST_BLITS_MIN:
        return (0, f"{meaning}, but the blitter drew {blits} sprites: the test did not reach it"), window_answer
    return (result, f"{meaning}, {blits} sprites by the blitter"), window_answer


def scenes(blitter_on):
    """{scene: the screen's bytes} for one boot"""
    name = "on" if blitter_on else "off"
    work = smoke.OUT / name
    drive = smoke.stage_drive(name, smoke.RELEASE_PRG)
    argv = smoke.hatari_command() + ["--harddrive", str(drive)]
    argv[argv.index("--machine") + 1] = "ste"
    session = HeadlessSession(argv, log_path=work / "hatari.log", fifo_path=work / "hatari.fifo", work_dir=work / "work")
    shots = {}
    try:
        base = smoke.wait_for_load(session, smoke.RELEASE_PRG)
        symbols = smoke.c_symbols("release")

        def at(symbol):
            return smoke.runtime(base, symbols[symbol])

        def screen(scene):
            front = int.from_bytes(session.savebin("front.bin", at("screen_front"), POINTER_BYTES), "big")
            shots[scene] = session.savebin(f"{scene}.bin", front, SCREEN_BYTES)
            session.screenshot(work / f"{scene}.png")

        menu = smoke.arm_marker(session, "menu", at("select_poll"))
        setup = smoke.arm_marker(session, "setup", at("player_setup_screen"))
        if not smoke.press_until(session, None, [menu], "waiting for the main menu"):
            raise SystemExit(f"{name}: the main menu never came")
        session.wait(smoke.MENU_SETTLE_SECONDS)
        if not blitter_on:
            session.key(KEY_V)
        enabled = session.savebin("enabled.bin", at("ste_enabled"), 1)[0]
        if bool(enabled & 1) != blitter_on:
            raise SystemExit(f"{name}: the blitter is {'on' if enabled & 1 else 'off'}")
        if not smoke.press_until(session, smoke.F2, [setup], "pressing F2 (new game)"):
            raise SystemExit(f"{name}: the set-up screen never came")
        session.wait(REDRAW_SECONDS)
        screen("setup")
        session.key(KEYPAD_1)
        session.wait(REDRAW_SECONDS)
        screen("setup_picked")
    finally:
        session.close()
    return shots


def main():
    smoke.OUT = smoke.PROJECT / "out" / "blit_check"
    (result, meaning), (window, window_meaning) = selftest()
    print(f"self-test (sprites, every shift): {meaning}")
    print(f"self-test (the smooth scroll's window, every group and skew): {window_meaning}")
    failed = (result != SELFTEST_IDENTICAL) + (window != SELFTEST_IDENTICAL)
    on, off = scenes(True), scenes(False)
    for scene in on:
        same = on[scene] == off[scene]
        first = next((n for n in range(SCREEN_BYTES) if on[scene][n] != off[scene][n]), None)
        print(f"{scene}: {'identical' if same else f'DIFFERENT from byte {first}'}")
        failed += not same
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
