"""Case generators for batch 70: animate_unit_move, a unit animated along a path of adjacent hexes over batch 61's
board scene.

Each step swaps once per turn of the unit's facing and MOVE_SLIDE_FRAMES times for the slide, and the end once more;
the generator predicts that count exactly (the turn table from the program image, the direction from the C
hex_direction_to) and schedules one VBL store per swap as batch 38 does. One or two steps, so at most about 39
swaps, within the kit's OS_SCHED_MAX (64). Sound state as batch 60 (sfx_loop, then stop_looping_sample).
"""
import ctypes

import harness
from recreate_kit.batch.cases import case
from gen_batch7 import neighbours_of
from gen_batch38 import _flip
from gen_batch61 import _board
from gen_batch62 import _set
from world import BARGE, BOARD_ROWS, BOAT, FACING, RECORD, TYPE, UNIT_TABLE, UNITS

PATH_COLS, PATH_ROWS = 0x55000, 0x55010
UNIT_TURN_TABLE, UNIT_TURN_ROW = 0x29baa, 12
SLIDE_FRAMES, FACINGS = 15, 6
SCHED_MAX = 64

_IMAGE = harness.candidate_image(harness.make_image({}))   # the program's own tables
harness._lib.hex_direction_to.argtypes = [ctypes.POINTER(ctypes.c_uint8)] + [ctypes.c_int16] * 4
harness._lib.hex_direction_to.restype = ctypes.c_int16


def _turn(facing, towards):
    at = UNIT_TURN_TABLE + facing * UNIT_TURN_ROW + towards * 2
    return (_IMAGE[at] << 8) | _IMAGE[at + 1]


def _swaps(facing, path):
    """the swaps the move makes: per step its facing's turns towards the next hex, then the slide; one at the end"""
    swaps = 1
    facing = facing if facing < FACINGS else 0
    for (col, row), (col2, row2) in zip(path, path[1:]):
        towards = harness._lib.hex_direction_to(_IMAGE, col, row, col2, row2)
        while True:
            previous, facing = facing, _turn(facing, towards)
            swaps += facing != previous
            if facing == towards:
                break
        swaps += SLIDE_FRAMES
    return swaps, facing


@case("animate_unit_move", count=12, poison=False, max_insns=400_000_000)
def animate_unit_move(rng, shift):
    """one or two steps (a barge's path a hex longer, as it moves one fewer), from any facing (past 5 too), now and
    then off screen so the view recentres; no steps at all once in a while"""
    while True:
        pokes = _board(rng, shift)
        unit = rng.randrange(1, UNITS)
        kind = rng.choice((BARGE, BOAT, None, None))
        if kind:
            _set(pokes, unit, TYPE, [kind])
        facing = rng.choice((rng.randrange(FACINGS), rng.randrange(FACINGS), 7))
        _set(pokes, unit, FACING, [facing])
        steps = rng.choice((0, 1, 1, 2))
        moving = steps - (pokes[UNIT_TABLE][unit * RECORD + TYPE] == BARGE)   # the world's own barges too
        hx = rng.randrange(BOARD_ROWS * 37)
        path = [divmod(hx, BOARD_ROWS)]
        for _ in range(steps):
            hx = rng.choice(neighbours_of(*path[-1]))
            path.append(divmod(hx, BOARD_ROWS))
        swaps, _ = _swaps(facing, path[:moving + 1]) if steps else (0, None)   # a barge's one step: no slide, the end's swap
        if swaps > SCHED_MAX:
            continue
        pokes.update({PATH_COLS: bytes(c for c, _ in path) + bytes(4), PATH_ROWS: bytes(r for _, r in path) + bytes(4)})
        if swaps:
            _flip(rng, shift, pokes, swaps=swaps)
        yield [unit, steps, PATH_COLS, PATH_ROWS], pokes
