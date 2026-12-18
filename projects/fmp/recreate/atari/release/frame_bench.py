#!/usr/bin/env python3
"""How fast the board feels, measured in Hatari: the human turn's frame and the edge scroll's VBLs a hex.

    python3 atari/release/frame_bench.py [SIDE:MACHINE ...]     # default: release:st release:ste
                                                                # SIDE original or release, MACHINE st or ste

Each run boots the program at real speed (fast-forward off: the screen swap waits on real VBLs), loads PROBLEM2 as
smoke.py loads it (the original from its .stx in drive A, which its load asks for) and, on the human's turn:
- the idle frame: the view first brought to (0, 0) by the pointer held at the left, then the top edge (one scene for
  every run: the load leaves the pointer at the file selector's click, the edge scroll moving the view meanwhile at
  the build's own pace, so the scene, and with it the frame, depended on the build), then the pointer still on the
  board, _frclock at a screen swap and IDLE_SWAPS swaps later (breakpoints on swap_screens, then on its trap handler);
- the edge scroll in each direction (right, left, down, up): the pointer first held at the opposite edge until the
  view is at the board's other end, then at the edge, every POKE_EVERY_SECONDS (a poke the IKBD's packets would
  overwrite; none come here); _frclock when the view first leaves that end (by one hex, or two where the STE's glide
  steps two at a time) and when it reaches this end, so a hex's VBLs are the difference over the hexes between.
  "First reaches": the release build's slide sets the view back to the step's start for its in-between frames, never
  past the step, so the first time the variable holds a value is the step's own.
Each breakpoint saves _frclock to a file itself: Hatari's breakpoint output reaches the log late, or not at all
before the session closes. The idle frame's second breakpoint is armed by the first's hit, so both count one swap.

Not a pass/fail check: the numbers are what the STE work is measured by (STATUS.md "The STE's hardware scroll").
"""
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
from hatari_headless import HeadlessSession, action_file            # noqa: E402

FRCLOCK = 0x466                                  # _frclock: VBLs since boot
LONG, WORD = 4, 2
# the original's addresses (names.txt) of what the runs touch; the release program's come from its symbols
ORIGINAL_AT = {"select_poll": smoke.MAIN_MENU_LOOP, "file_selector": smoke.FILE_SELECTOR, "find_rect_at": 0x171fe,
               "mouse_x": smoke.MOUSE_X, "mouse_y": smoke.MOUSE_Y, "mouse_buttons": smoke.MOUSE_BUTTONS,
               "swap_screens": 0x26a4a, "swap_screens_trap5": 0x26a7e, "view_row": 0x2ab6c, "view_col": 0x2ab6e}
BOARD_MIDDLE = (160, 100)                        # the pointer away from every edge
# (direction, the view's variable, the value it starts from and the one it ends at (VIEW_MAX_ROW, VIEW_MAX_COL:
# include/hex.h), the edge it scrolls by, the opposite edge): x past EDGE_RIGHT scrolls the rows, y past EDGE_BOTTOM
# the columns (include/misc.h)
RIGHT_EDGE, LEFT_EDGE, BOTTOM_EDGE, TOP_EDGE = (319, 100), (0, 100), (160, 199), (160, 0)
SCROLLS = (("right", "view_row", 0, 13, RIGHT_EDGE, LEFT_EDGE), ("left", "view_row", 13, 0, LEFT_EDGE, RIGHT_EDGE),
           ("down", "view_col", 0, 28, BOTTOM_EDGE, TOP_EDGE), ("up", "view_col", 28, 0, TOP_EDGE, BOTTOM_EDGE))
IDLE_SWAPS = 40
SIDES, MACHINES = ("original", "release"), ("st", "ste")
IDLE_DEADLINE_SECONDS = 120
SETTLE_SECONDS = 2
POKE_EVERY_SECONDS = 0.5
SCROLL_DEADLINE_SECONDS = 180


def load_problem2(session, at, base, symbols):
    """smoke.py's route into a game: F5, the disk prompt passed, a click on no button until the selector polls
    (smoke.click_nothing), F2 picks PROBLEM2, Return loads it: a human's turn"""
    selector = smoke.arm_marker(session, "selector", at("file_selector"))
    clicked = smoke.arm_marker(session, "clicked", at("find_rect_at"))
    smoke.press_until(session, smoke.F5, [selector], "pressing F5 (load)")
    if not smoke.press_until(session, smoke.RETURN, [selector], "passing the disk prompt"):
        raise SystemExit("F5 and the disk prompt never brought the file selector")
    if not smoke.click_nothing(session, base, clicked, symbols):
        raise SystemExit("the file selector never took the click")
    session.key(smoke.F2)
    session.key(smoke.RETURN)
    session.wait(smoke.LOADED_SECONDS)


def point(session, at, xy):
    session.poke(at("mouse_x"), *xy[0].to_bytes(WORD, "big"))
    session.poke(at("mouse_y"), *xy[1].to_bytes(WORD, "big"))


def save_frclock(session, name):
    """the debugger command saving _frclock (VBLs since boot) to the file `name`.bin, and that file's path. Each
    breakpoint saves it itself: Hatari's breakpoint output reaches the log late, or not before the session closes"""
    saved = session.work / f"{name}.bin"
    saved.unlink(missing_ok=True)
    return f"savebin {saved} ${FRCLOCK:x} ${LONG:x}", saved


def frclock_at(session, name, condition, *more):
    """_frclock when the breakpoint `condition` first triggers (`more` debugger commands run then too): the file's
    path"""
    command, saved = save_frclock(session, name)
    session.arm(f"b {condition} :once :quiet " + action_file(session.work, f"{name}.txt", command, *more))
    return saved


def wait_for(session, paths, deadline, doing, between=None):
    """the files' longs once each is written; `between` called while waiting"""
    while not all(path.exists() and path.stat().st_size == LONG for path in paths):
        if time.monotonic() > deadline:
            raise SystemExit(f"{doing}: timed out")
        session.require_alive(doing)
        if between:
            between()
        session.wait(POKE_EVERY_SECONDS)
    return [int.from_bytes(path.read_bytes(), "big") for path in paths]


def scroll_home(session, at, variable, value, opposite, deadline):
    """the view's `variable` brought to `value` by the pointer held at the `opposite` edge"""
    address = at(variable)
    while int.from_bytes(session.savebin("view.bin", address, WORD), "big") != value:
        if time.monotonic() > deadline:
            raise SystemExit(f"{variable} never came to {value}")
        point(session, at, opposite)
        session.wait(POKE_EVERY_SECONDS)


def idle_frame(session, at):
    """VBLs per screen swap with the pointer still, at the view (0, 0): _frclock at a swap and IDLE_SWAPS swaps
    later"""
    deadline = time.monotonic() + SCROLL_DEADLINE_SECONDS
    for _, variable, start, _, _, opposite in SCROLLS:
        if start == 0:
            scroll_home(session, at, variable, 0, opposite, deadline)
    point(session, at, BOARD_MIDDLE)
    session.wait(SETTLE_SECONDS)
    # the second breakpoint armed by the first's hit, on the swap's trap handler (another address: the swap the first
    # stopped at is its first hit), so it breaks IDLE_SWAPS swaps after the first
    last_command, last = save_frclock(session, "idle_last")
    last_arm = (f"b pc = ${at('swap_screens_trap5'):x} :{IDLE_SWAPS + 1} :once :quiet "
                + action_file(session.work, "idle_last.txt", last_command))
    first_command, first = save_frclock(session, "idle_first")
    session.arm(f"b pc = ${at('swap_screens'):x} :once :quiet "
                + action_file(session.work, "idle_first.txt", first_command, last_arm))
    a, b = wait_for(session, [first, last], time.monotonic() + IDLE_DEADLINE_SECONDS, "counting screen swaps")
    return (b - a) / IDLE_SWAPS


def scroll_step(session, at, variable, start, end, edge, opposite):
    """VBLs per hex of the edge scroll from the view's `variable` at `start`: from its first step (one hex, or two
    where the STE's glide steps two hexes at a time: include/playfield.h) to the view at `end`"""
    address = at(variable)
    deadline = time.monotonic() + SCROLL_DEADLINE_SECONDS
    scroll_home(session, at, variable, start, opposite, deadline)
    point(session, at, BOARD_MIDDLE)
    session.wait(SETTLE_SECONDS)
    first_value = session.work / f"{variable}_first_value.bin"
    first_value.unlink(missing_ok=True)
    leaves = f"(${address:x}).w > ${start:x}" if end > start else f"(${address:x}).w < ${start:x}"
    first = frclock_at(session, f"{variable}_first", leaves, f"savebin {first_value} ${address:x} ${WORD:x}")
    last = frclock_at(session, f"{variable}_last", f"(${address:x}).w = ${end:x}")
    a, b = wait_for(session, [first, last], deadline, f"scrolling {variable}", lambda: point(session, at, edge))
    point(session, at, BOARD_MIDDLE)
    session.wait(SETTLE_SECONDS)
    return (b - a) / abs(end - int.from_bytes(first_value.read_bytes(), "big"))


def measure(side, machine):
    smoke.OUT = smoke.PROJECT / "out" / "frame_bench"
    name = f"{side}_{machine}"
    work = smoke.OUT / name
    original = side == "original"
    if original and smoke.STX is None:
        raise SystemExit("the original needs its .stx, alone, in the folder that holds the repository")
    prg = smoke.ORIGINAL_PRG if original else smoke.RELEASE_PRG
    drive = smoke.stage_drive(name, prg)
    argv = smoke.hatari_command(smoke.STX if original else None) + ["--harddrive", str(drive)]
    argv[argv.index("--machine") + 1] = machine
    argv[argv.index("--fast-forward") + 1] = "off"
    log = work / "hatari.log"
    session = HeadlessSession(argv, log_path=log, fifo_path=work / "hatari.fifo", work_dir=work / "work")
    try:
        base = smoke.wait_for_load(session, prg)
        if base is None:
            raise SystemExit(f"{prg} never appeared in RAM")
        symbols = None if original else smoke.c_symbols("release")

        def at(symbol):
            return smoke.runtime(base, ORIGINAL_AT[symbol] if original else symbols[symbol])

        menu = smoke.arm_marker(session, "menu", at("select_poll"))
        if not smoke.press_until(session, None, [menu], "waiting for the main menu"):
            raise SystemExit("the main menu never came")
        session.wait(smoke.MENU_SETTLE_SECONDS)
        load_problem2(session, at, base, symbols)
        result = {"idle": idle_frame(session, at)}
        for direction, variable, start, end, edge, opposite in SCROLLS:
            result[direction] = scroll_step(session, at, variable, start, end, edge, opposite)
        session.screenshot(work / "end.png")
    finally:
        session.close()
    faults = smoke.program_faults(log)
    if faults:
        raise SystemExit(f"{name}: the program faulted: " + "; ".join(faults[:3]))
    return result


def main():
    runs = [argument.split(":") for argument in sys.argv[1:]] or [["release", "st"], ["release", "ste"]]
    if any(len(run) != 2 or run[0] not in SIDES or run[1] not in MACHINES for run in runs):
        print(__doc__.split("\n\n")[1])
        return 1
    if not smoke.RELEASE_PRG.exists() and any(side == "release" for side, _ in runs):
        print(f"no {smoke.RELEASE_PRG}: make release first")
        return 1
    print(f"{'':16} {'idle frame':>10}" + "".join(f" {d[0]:>8}" for d in SCROLLS) + "   (VBLs, a frame or a hex; 50 a second)")
    for side, machine in runs:
        result = measure(side, machine)
        cells = f"{result['idle']:10.2f}" + "".join(f" {result[d[0]]:8.2f}" for d in SCROLLS)
        print(f"{side + ' ' + machine:16} {cells}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
