"""Case generators for batch 42: the panel drags (their swaps scheduled as in batch 38).

A drag runs while poll_select_input sees the button down, so each case starts with it down and schedules its
release at poll_select_input's first read (SELECT_POLL_PC) after a few frames, each frame one swap: at most 7
frames, as a run may schedule 8 stores.
"""
from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from gen_batch25 import (ACTION_MODE, DIGIT_SPRITES, GAME_SETTING_A, HOLD_COUNTS, ORE_ABOARD, ORE_SPRITES, SAVED_ACTION_POINTS,
                         TURRETS_LEFT)
from gen_batch31 import BUFFER as OVERVIEW_BUFFER, PAK_SCREEN_BUFFER
from gen_batch33 import VIEW_ROW
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch40 import MAX_COL, MAX_ROW, MOUSE_X
from gen_misc import LAST_KEY, MINIMAP, MOUSE_BUTTONS
from world import TYPE, UNITS, long, word

PANEL_XY, SCROLL, RECTS = 0x55000, 0x55010, 0x55100   # scratch: the panel corner words, the list scroll, a rect table
UNIT_PANEL_RECTS_PTR, ACTIVE_BUTTONS_PTR = 0x2aee2, 0x2a9ec
LIST_SCROLL_UP, LIST_SCROLL_DOWN = 0x2ae66, 0x2ae64
RECT_IDS = (5, 6, 7, 8, 9, 2)                # the panel's buttons handled, and one that is not
RECT_W, RECT_H = 16, 12


def _unit_panel(rng, state, pokes, shift):
    """what draw_selected_unit_panel reads (batch 25); a unit number of a kind it draws"""
    kind = rng.choice((5, 6, 7, 9, 1, 8))
    units = [u for u in range(1, UNITS) if state.records[u][TYPE] == kind] or [1]
    pokes.update({ACTION_MODE + shift: word(rng.choice((0, 1, 1))), GAME_SETTING_A + shift: word(rng.choice((0, 1))),
                  DIGIT_SPRITES + shift: pokes[ORE_SPRITES + shift],
                  SAVED_ACTION_POINTS + shift: b"".join(word(rng.choice((0, 5, 10))) for _ in range(5))})
    for table, top in ((HOLD_COUNTS, 30), (TURRETS_LEFT, 4), (ORE_ABOARD, 25)):
        pokes[table + shift] = b"".join(word(rng.randrange(top)) for _ in range(5))
    return rng.choice(units)


def _drag(rng, shift, other_stores=()):
    """a scene with the board, the button down and the mouse somewhere; its release after `frames` frames"""
    state, pokes = _scene(rng, shift)
    _board(rng, shift, pokes)
    pokes[VIEW_ROW + shift] = word(rng.randrange(0, MAX_ROW + 1)) + word(rng.randrange(0, MAX_COL + 1))
    pokes[MOUSE_X + shift] = word(rng.randrange(0, 320)) + word(rng.randrange(0, 200))
    pokes[MOUSE_BUTTONS + shift], pokes[LAST_KEY + shift] = bytes([rng.randrange(1, 4)]), b"\0"
    pokes[PANEL_XY] = word(rng.randrange(-20, 300)) + word(rng.randrange(-20, 200))
    frames = rng.choice((0, 1, 2, 3, 7))
    release = [*other_stores, {"pc": SELECT_POLL_PC + shift, "nth": frames + 1, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0}]
    return state, pokes, frames, release


@case("drag_unit_panel", count=30, poison=False, max_insns=600_000_000)
def drag_unit_panel(rng, shift):
    while True:
        state, pokes, frames, release = _drag(rng, shift)
        unit = _unit_panel(rng, state, pokes, shift)
        pokes[UNIT_PANEL_RECTS_PTR + shift] = long(RECTS)
        pokes[ACTIVE_BUTTONS_PTR + shift] = long(RECTS + 0x80)
        pokes[RECTS + 0x80] = b"".join(word(v) for v in (5, 0, 15, 0, 11, 7, 20, 40, 0, 11, 0xffff))   # a template
        _flip(rng, shift, pokes, swaps=frames, schedule=release)
        yield [unit, PANEL_XY, PANEL_XY + 2, rng.randrange(0, 320), rng.randrange(0, 200), rng.choice((0, rng.randrange(0, 69)))], pokes


@case("drag_status_panel", count=30, poison=False, max_insns=600_000_000)
def drag_status_panel(rng, shift):
    """over the board or the overview, with or without the unit panel"""
    while True:
        state, pokes, frames, release = _drag(rng, shift)
        unit = _unit_panel(rng, state, pokes, shift) if rng.random() < 0.6 else 0
        overview = rng.choice((0, 0, 1))
        if overview:                             # draw_overview's banks and buffer, as batch 31
            for pointer in (0x2b110, 0x2b1bc, 0x2b122):
                pokes[pointer + shift] = pokes[0x2b108 + shift]
            pokes.update({PAK_SCREEN_BUFFER + shift: long(OVERVIEW_BUFFER), OVERVIEW_BUFFER: bytes(rng.randrange(256) for _ in range(32000)),
                          MINIMAP + shift: word(rng.randrange(3))})
            frames = min(frames, 2)              # the overview is slow: fewer frames
            release[-1]["nth"] = frames + 1
        _flip(rng, shift, pokes, swaps=frames, schedule=release)
        yield [PANEL_XY, PANEL_XY + 2, rng.randrange(0, 320), rng.randrange(0, 200), rng.randrange(0, 200), rng.randrange(0, 100), unit,
               rng.choice((0, rng.randrange(0, 69))), overview], pokes


@case("handle_unit_panel_click", count=60, poison=False, max_insns=600_000_000)
def handle_unit_panel_click(rng, shift):
    """a click on each button (or none), the scroll at its ends, the forced scrolls; a drag on button 7"""
    while True:
        state, pokes, frames, release = _drag(rng, shift)
        unit = _unit_panel(rng, state, pokes, shift)
        rects, x0 = b"", rng.randrange(0, 200)
        for n, rid in enumerate(RECT_IDS):       # a row of buttons
            left = x0 + n * RECT_W
            rects += b"".join(word(v) for v in (rid, left, left + RECT_W - 1, 50, 50 + RECT_H - 1))
        pokes[RECTS] = rects + word(0xffff)
        pokes[UNIT_PANEL_RECTS_PTR + shift] = long(RECTS)
        pokes[ACTIVE_BUTTONS_PTR + shift] = long(RECTS)
        target = rng.randrange(len(RECT_IDS) + 1)   # past the row: no button
        x, y = x0 + target * RECT_W + rng.randrange(RECT_W), 50 + rng.randrange(RECT_H)
        forced = rng.choice((0, 0, 0, 1, 2))
        pokes[LIST_SCROLL_UP + shift], pokes[LIST_SCROLL_DOWN + shift] = word(forced == 1), word(forced == 2)
        pokes[SCROLL] = word(rng.choice((0, 1, 71, 72, rng.randrange(0, 73))))
        button = 5 if forced == 1 else 6 if forced == 2 else RECT_IDS[target] if target < len(RECT_IDS) else -1
        dragging = button == 7
        _flip(rng, shift, pokes, swaps=frames if dragging else 0, schedule=release if dragging else ())
        yield [unit, PANEL_XY, PANEL_XY + 2, SCROLL, x, y], pokes
