"""Case generators for batch 71: the AI's movers, ai_move_unit_along and ai_move_barge, on a path of adjacent hexes
from the unit's hex (a barge's from either of its two).

Most cases do not animate (the moves alone, on batch 7's worlds); some do, over batch 61's board scene with
batch 70's swap prediction and schedule. A barge's single step goes either next to its rear hex (the pivot) or
elsewhere; steps run from 0 (and -1, which neither mover handles as a move).
"""
import ctypes

import harness
from recreate_kit.batch.cases import case
from gen_batch7 import neighbours_of
from gen_batch38 import _flip
from gen_batch61 import _board
from gen_batch62 import _set
from gen_batch70 import _IMAGE, SCHED_MAX, _swaps
from world import BARGE, BOARD_ROWS, COL, FACING, HEXES, RECORD, TYPE, UNIT_TABLE, UNITS, world

PATH_COLS, PATH_ROWS = 0x55000, 0x55010
harness._lib.hexes_adjacent.argtypes = [ctypes.POINTER(ctypes.c_uint8)] + [ctypes.c_int16] * 4
harness._lib.hexes_adjacent.restype = ctypes.c_uint32


def _path(rng, start, steps):
    path = [start]
    for _ in range(max(steps, 0) + 1):            # a hex past the end too: the movers read only up to `steps`
        path.append(divmod(rng.choice(neighbours_of(*path[-1])), BOARD_ROWS))
    return path


def _move(rng, shift, barge):
    while True:
        animate = rng.random() < 0.25
        pokes = _board(rng, shift) if animate else world(rng, shift)[1]
        unit = rng.randrange(1, UNITS)
        if barge:
            _set(pokes, unit, TYPE, [BARGE])
        facing = rng.choice((rng.randrange(6), 7))
        _set(pokes, unit, FACING, [facing])
        steps = rng.choice((1, 1, 2, 3, 0, -1)) if not animate else rng.choice((1, 2))
        first = divmod(rng.randrange(HEXES), BOARD_ROWS)
        other = divmod(rng.choice(neighbours_of(*first)), BOARD_ROWS)
        path = _path(rng, first, steps)
        if barge and steps == 1 and rng.random() < 0.5:   # the pivot: the path's second hex next to the rear one
            rear = other
            candidates = [divmod(hx, BOARD_ROWS) for hx in neighbours_of(*first) if hx in neighbours_of(*rear)]
            if candidates:
                path[1] = rng.choice(candidates)
        on_front = rng.random() < 0.5                 # the path starts on the record's first hex, or its second
        hexes = (first, other) if on_front else (other, first)
        _set(pokes, unit, COL, [hexes[0][0], hexes[0][1], hexes[1][0], hexes[1][1]] if barge else [first[0], first[1]])
        rear_hex = hexes[1] if on_front else hexes[0]
        pivot = barge and steps == 1 and harness._lib.hexes_adjacent(_IMAGE, *path[1], *rear_hex) & 0xffff   # the C, as the mover asks
        if animate and pivot:                         # the pivot never animates
            animate = False
        elif animate:
            unit_type = pokes[UNIT_TABLE][unit * RECORD + TYPE]
            moving = steps - (unit_type == BARGE)
            swaps, _ = _swaps(facing, path[:moving + 1])
            if swaps > SCHED_MAX:
                continue
            _flip(rng, shift, pokes, swaps=swaps)
        if not barge and not animate and steps > 0 and rng.random() < 0.3:   # a last step to no neighbour: no facing
            path[steps] = divmod(rng.randrange(HEXES), BOARD_ROWS)
        before = divmod(rng.choice(neighbours_of(*path[0])), BOARD_ROWS)   # the bytes before the path: a neighbour,
        pokes.update({PATH_COLS - 1: bytes([before[0]] + [c for c, _ in path]) + bytes(4),   # which steps 0 must not read
                      PATH_ROWS - 1: bytes([before[1]] + [r for _, r in path]) + bytes(4)})
        yield [UNIT_TABLE + unit * RECORD, unit, steps, int(animate), PATH_COLS, PATH_ROWS], pokes


@case("ai_move_unit_along", count=150, poison=False, max_insns=400_000_000)
def ai_move_unit_along(rng, shift):
    yield from _move(rng, shift, barge=False)


@case("ai_move_barge", count=200, poison=False, max_insns=400_000_000)
def ai_move_barge(rng, shift):
    yield from _move(rng, shift, barge=True)
