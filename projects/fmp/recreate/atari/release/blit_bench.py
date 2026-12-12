#!/usr/bin/env python3
"""The blitter's worth, measured in Hatari: a routine's cycles per call on an STE, the blitter on against off.

    python3 atari/release/blit_bench.py [--game] [FUNCTION ...]     # default: copy_160_byte_blocks

Musashi (make test, make profile) has no blitter, so the release build is timed in Hatari: breakpoints at the routine's
entry and at the instruction after each call of it (exits: a tail jump returns there too) evaluate the debugger's
CycleCounter into the log, and the median of the pairs is a call's cycles (an interrupt inside a call lengthens it;
the median leaves those out). A call through a register is not seen as an exit: count entries then (frames, say).
Two boots of an STE: the blitter on (as an STE starts), and V pressed first (off). Each plays the intro (F1: the
screen copies, the sprites and the title every frame) or, with --game, loads PROBLEM2 (load_problem2) and scrolls
the map during the human's turn, B and H in turn (handle_hotkeys: the view a hex right, left, redrawn each time).

Breakpoint timing on a running game is coarse (tail calls, calls of different kinds under one name): the decisions
rest on the test build's benchmark (blit_check.py, src/ste_blit.c "THE BENCHMARK"), this tool on whole-scene counts.
"""
import re
import statistics
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
import splice                                                       # noqa: E402
from hatari_headless import HeadlessSession                         # noqa: E402

KEY_V, F1 = 0x2f, 0x3b
ENTRY_MARK, EXIT_MARK = 0x1111, 0x2222           # evaluated before the counter, to tell the two apart in the log
INTRO_SECONDS = 25                               # F1 to the measurement: the intro's sample, title and music running
KEY_SCROLL_RIGHT, KEY_SCROLL_LEFT = 0x30, 0x23   # B, H (players.h KEY_VIEW_RIGHT, KEY_VIEW_LEFT)
SCROLL_EVERY_SECONDS = 0.5
MEASURE_SECONDS = 10
RELEASE_ELF = splice.RECREATE / "build" / "release" / "release.elf"
EVALUATED = re.compile(r"^= .*#(\d+) \(dec\)")


def exits(function):
    """where a call of the function ends: the instruction after each `jsr`/`bsr` to it (a function that leaves by a
    tail jump, as draw_terrain into copy_32000_bytes, comes back there too, never through an rts of its own)"""
    listing = subprocess.run([splice.CROSS + "objdump", "-d", "--no-show-raw-insn", str(RELEASE_ELF)],
                             capture_output=True, text=True, check=True).stdout.splitlines()
    found = []
    for number, line in enumerate(listing):
        if re.search(rf"\b(jsr|bsr[sw]?)\s+[0-9a-f]+ <{function}>", line):
            following = listing[number + 1].strip()
            found.append(int(following.split(":")[0], 16))
    return found


def load_problem2(session, at):
    """smoke.py's route into a game: F5 (load), the disk prompt passed, a click on no button until the selector polls,
    F2 picks PROBLEM2 and Return loads it: a human's turn"""
    selector = smoke.arm_marker(session, "selector", at("file_selector"))
    clicked = smoke.arm_marker(session, "clicked", at("find_rect_at"))
    smoke.press_until(session, smoke.F5, [selector], "pressing F5 (load)")
    smoke.press_until(session, smoke.RETURN, [selector], "passing the disk prompt")
    session.wait(smoke.MENU_SETTLE_SECONDS)
    while not clicked.exists():
        session.poke(at("mouse_x"), 0, 0)
        session.poke(at("mouse_y"), 0, 0)
        session.poke(at("mouse_buttons"), smoke.LEFT_BUTTON)
        session.wait(smoke.CLICK_HOLD_SECONDS)
        session.poke(at("mouse_buttons"), 0)
        session.wait(smoke.PRESS_EVERY_SECONDS)
    session.key(smoke.F2)
    session.key(smoke.RETURN)
    session.wait(smoke.LOADED_SECONDS)


def measure(functions, blitter_on, game=False):
    name = "on" if blitter_on else "off"
    work = smoke.OUT / name
    drive = smoke.stage_drive(name, smoke.RELEASE_PRG)
    argv = smoke.hatari_command() + ["--harddrive", str(drive)]
    argv[argv.index("--machine") + 1] = "ste"
    argv[argv.index("--fast-forward") + 1] = "off"
    log = work / "hatari.log"
    session = HeadlessSession(argv, log_path=log, fifo_path=work / "hatari.fifo", work_dir=work / "work")
    try:
        base = smoke.wait_for_load(session, smoke.RELEASE_PRG)
        symbols = smoke.c_symbols("release")
        menu = smoke.arm_marker(session, "menu", smoke.runtime(base, symbols["select_poll"]))
        smoke.press_until(session, None, [menu], "waiting for the main menu")
        session.wait(smoke.MENU_SETTLE_SECONDS)
        if not blitter_on:
            session.key(KEY_V)
        if game:
            load_problem2(session, lambda symbol: smoke.runtime(base, symbols[symbol]))
        else:
            session.key(F1)
            session.wait(INTRO_SECONDS)
        start = log.stat().st_size
        for function in functions:
            for mark, pcs in ((ENTRY_MARK, [symbols[function]]), (EXIT_MARK, exits(function))):
                action = work / f"{function}_{mark:x}.txt"
                action.write_text(f"e ${mark:x}\ne CycleCounter\ncont\n")
                for pc in pcs:
                    session.arm(f"b pc = ${smoke.runtime(base, pc):x} :quiet :file {action}")
            if game:
                for press in range(int(MEASURE_SECONDS / SCROLL_EVERY_SECONDS)):
                    session.key(KEY_SCROLL_RIGHT if press % 2 == 0 else KEY_SCROLL_LEFT)
                    session.wait(SCROLL_EVERY_SECONDS)
            else:
                session.wait(MEASURE_SECONDS)
            session.send("hatari-debug bc all")             # the breakpoints cleared before the next function
            session.wait(1)
            values = [int(m.group(1)) for m in map(EVALUATED.match, log.read_text(errors="replace")[start:].splitlines())
                      if m]
            start = log.stat().st_size
            calls, entered = [], None
            for mark, counter in zip(values[::2], values[1::2]):
                if mark == ENTRY_MARK:
                    entered = counter
                elif mark == EXIT_MARK and entered is not None:
                    calls.append((counter - entered) & 0xffffffff)
                    entered = None
            yield function, calls
    finally:
        session.close()


def main():
    game = "--game" in sys.argv
    functions = [a for a in sys.argv[1:] if a != "--game"] or ["copy_160_byte_blocks"]
    smoke.OUT = smoke.PROJECT / "out" / "blit_bench"
    results = {}
    for blitter_on in (True, False):
        for function, calls in measure(functions, blitter_on, game):
            results[function, blitter_on] = calls
    for function in functions:
        on, off = results[function, True], results[function, False]
        if not on or not off:
            print(f"{function}: no calls measured (on {len(on)}, off {len(off)})")
            continue
        on_median, off_median = statistics.median(on), statistics.median(off)
        print(f"{function}: blitter {on_median:,.0f} cycles ({len(on)} calls), 68000 {off_median:,.0f} ({len(off)} calls):"
              f" {off_median / on_median:.2f} times as fast")
    return 0


if __name__ == "__main__":
    sys.exit(main())
