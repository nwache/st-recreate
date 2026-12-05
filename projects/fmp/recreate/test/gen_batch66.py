"""Case generators for batch 66: deselect_unit (batch 65's end_unit_action, then the mode) and handle_crab_click, a
click while moving a unit: on its panel's cargo slots or close button, or on the board (take_from_hex,
place_item_at, a cargo slot through the unit's own hex).

The panel's drag button (7, drag_unit_panel) is left out of the rect table: drag_unit_panel's waits are scheduled at
sites the splice moves (it is splice=False), so that one call stays unpinned here. Sound state as batch 60 (nothing
playing, no poison pass), at most one ore in a unit's cargo (batch 62). The clicked hex comes from the C
hex_at_screen on the case's image, so cases can aim at the unit's own hex and at the hex the item was taken from.
"""
import ctypes

import harness
from recreate_kit.batch.cases import case
from gen_batch9 import _cursor
from gen_batch29 import CURSOR_SHAPE
from gen_batch42 import RECT_H, RECT_W, RECTS, UNIT_PANEL_RECTS_PTR
from gen_batch62 import _set, _world
from gen_batch64 import TURRET_RING, _clear
from gen_batch65 import ACTION_MODE, CARRIED_FROM, CARRIED_ITEM, CARRIED_ROW, MODE_MOVE, SELECTED_UNIT, _one_ore
from world import BOARD_COLS, BOARD_ROWS, CARGO, COL, G, HEXES, ORE_FIRST, OWNER, PONTOON, ROW, TYPE, UNIT_MAP, UNITS, long, word

STATUS_PANEL_SHOWN = 0x2abd6
REFS = 0x55000                                    # scratch: the unit and carried words the click updates
PANEL_IDS = (0, 1, 8, 2)                          # the cargo slots, close, and one that is not handled
CRAB = 5

harness._lib.hex_at_screen.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_int16, ctypes.c_int16, ctypes.c_int16,
                                       ctypes.POINTER(ctypes.c_int16), ctypes.POINTER(ctypes.c_int16)]
harness._lib.hex_at_screen.restype = None


def _hex_at(pokes, x, y, origin):
    """the hex the click lands on, from the C on this case's image (hex_at_screen reads VIEW_ROW there)"""
    scratch = harness.candidate_image(harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)}))
    col, row = ctypes.c_int16(), ctypes.c_int16()
    harness._lib.hex_at_screen(scratch, x, y, origin, ctypes.byref(col), ctypes.byref(row))
    return col.value, row.value


@case("deselect_unit", count=60, poison=False, max_insns=20_000_000)
def deselect_unit(rng, shift):
    """batch 65's end_unit_action cases, kept simple: an item taken out of a unit loaded back, or nothing carried"""
    while True:
        _, pokes = _world(rng, shift)
        pokes.update(_cursor(rng, shift))
        selected, carried = rng.randrange(1, UNITS), rng.choice((0, rng.randrange(1, UNITS), rng.randrange(ORE_FIRST, 0x100)))
        if 0 < carried < UNITS:
            _one_ore(pokes, carried)
        pokes.update({ACTION_MODE + shift: word(rng.choice((MODE_MOVE, 1))), SELECTED_UNIT + shift: word(selected),
                      CARRIED_ITEM + shift: word(carried), CARRIED_FROM + shift: word(rng.randrange(1, UNITS)),
                      CURSOR_SHAPE + shift: long(rng.randrange(1 << 32))})
        yield [rng.randrange(0, 8)], pokes


def _crab_cargos(rng):
    return ([0, 0, 0, 0], [0, 0, 0, 0], [rng.randrange(1, UNITS), 0, 0, 0], [0xf1, 0, 0, 0], [3, 4, 0, 0], [ORE_FIRST, 0, 0, 0])


@case("handle_crab_click", count=600, poison=False, max_insns=20_000_000)
def handle_crab_click(rng, shift):
    yield from transporter_click(rng, shift, CRAB, PANEL_IDS, _crab_cargos)


def transporter_click(rng, shift, unit_type, panel_ids, cargos, extra=lambda rng, shift, pokes: None, typed_share=0.5):
    """the selected transporter (of `unit_type` a `typed_share` of the time) the player's, its cargo one of `cargos`; an item in
    hand or not; a click on a panel button of `panel_ids` or on the board -- the transporter's own hex, an empty
    enterable hex, the hex the item was taken from; `extra` adds a type's own state"""
    while True:
        state, pokes = _world(rng, shift)
        pokes.update(_cursor(rng, shift))
        player = pokes[G["current_player"] + shift][1]
        unit = rng.randrange(1, UNITS)
        _set(pokes, unit, OWNER, [player])
        if rng.random() < typed_share:
            _set(pokes, unit, TYPE, [unit_type])
        _set(pokes, unit, CARGO, rng.choice(cargos(rng)))
        extra(rng, shift, pokes)
        carried = rng.choice((0, 0, rng.randrange(1, UNITS), rng.randrange(ORE_FIRST, 0x100), ORE_FIRST))
        if 0 < carried < UNITS:
            _one_ore(pokes, carried)
            if rng.random() < 0.3:                    # a pontoon put in from elsewhere is lifted off the board
                _set(pokes, carried, TYPE, [PONTOON])
        origin = rng.randrange(0, BOARD_COLS - 10)
        x, y = rng.randrange(0, 320), rng.randrange(0, 200)
        pokes[G["view_col"] + shift] = word(origin)
        col, row = _hex_at(pokes, x, y, origin)
        on_board = 0 <= col < BOARD_COLS and 0 <= row < BOARD_ROWS
        if on_board and rng.random() < 0.3:           # the click on the unit's own hex
            _set(pokes, unit, COL, [col & 0xff, row & 0xff])
        if on_board and rng.random() < 0.6:           # an empty, enterable hex there (and around it, for a barge)
            hx = col * BOARD_ROWS + row
            pokes[UNIT_MAP] = pokes[UNIT_MAP][:hx] + b"\0" + pokes[UNIT_MAP][hx + 1:]
            _clear(pokes, [c * BOARD_ROWS + r for c in range(col - 1, col + 2) for r in range(row - 1, row + 2)
                           if 0 <= c < BOARD_COLS and 0 <= r < BOARD_ROWS])
        taken = (col, row) if rng.random() < 0.5 else divmod(rng.randrange(HEXES), BOARD_ROWS)
        ring = [rng.randrange(HEXES) for _ in range(rng.randrange(6))]
        if on_board and rng.random() < 0.8:
            ring.append(col * BOARD_ROWS + row)
        pokes[TURRET_RING + shift] = b"".join(word(hx // BOARD_ROWS) + word(hx % BOARD_ROWS) for hx in ring) + word(0xffff)
        rects, x0, y0 = b"", rng.randrange(0, 250), rng.randrange(0, 180)
        for n, rid in enumerate(panel_ids):
            left = x0 + n * RECT_W
            rects += b"".join(word(v) for v in (rid, left, left + RECT_W - 1, y0, y0 + RECT_H - 1))
        if rng.random() < 0.4:                        # the click on a panel button
            x, y = x0 + rng.randrange(len(panel_ids)) * RECT_W + 3, y0 + 2
        pokes.update({RECTS: rects + word(0xffff), UNIT_PANEL_RECTS_PTR + shift: long(RECTS),
                      STATUS_PANEL_SHOWN + shift: word(rng.choice((1, 1, 0))), G["view_col"] + shift: word(origin),
                      CARRIED_FROM + shift: word(rng.choice((0, 0, unit, rng.randrange(1, UNITS)))),
                      CARRIED_ROW + shift: word(taken[1]) + word(taken[0]), REFS: word(unit) + word(carried),
                      CURSOR_SHAPE + shift: long(rng.randrange(1 << 32))})
        yield [REFS, REFS + 2, REFS + 4, REFS + 6, x, y], pokes
