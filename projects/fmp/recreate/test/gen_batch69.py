"""Case generators for batch 69: handle_astronef_click, a click while an astronef is selected -- batch 66's
transporter_click cases on an astronef, with its hold list's scroll (a word by reference), the panel's forced-scroll
flags, scroll / toggle buttons, and the `locked` word (off the panel: the carried barge rotated).

Two sounds in one click would hang the original (the first leaves SAMPLE_PLAYING set; no IRQ ends it), so: a
carried unit carries no ore (building it into the hold plays sfx_01 per ore, then sfx_04_b), and with ore in hand
the current player is a computer (load_ore_into's own sfx_01 is a human's only; the click's sfx_01 follows). As
batch 66, the drag button is left out (unpinned).
"""
from recreate_kit.batch.cases import case
from gen_batch42 import RECTS
from gen_batch62 import _set
from gen_batch65 import CARRIED_FROM, CARRIED_ROW
from gen_batch64 import _clear
from gen_batch66 import REFS, _hex_at, transporter_click
from world import (BOARD_COLS, BOARD_ROWS, CARGO, COL, FACING, G, ORE_FIRST, OWNER, RECORD, SLOT, TYPE, UNIT_LISTS, UNIT_MAP, UNIT_TABLE,
                   UNITS, word)

ASTRONEF = 9
ASTRONEF_PANEL_IDS = (0, 1, 2, 3, 5, 6, 8, 9, 4)   # four hold entries, scroll down / up, close, toggle, one not handled
SCROLL_REF = REFS + 4                             # appended to the unit and carried words (the panel refs, drag only, unused)
FORCE_SCROLL_DOWN, FORCE_SCROLL_UP = 0x2ae66, 0x2ae64
HOLD_LIST_LAST = 0x48
PLAYER_KIND = 0x2ab8c


def _cargos(rng):
    return ([0, 0, 0, 0],)


def _no_ore_aboard(pokes, unit):
    at = unit * RECORD + CARGO
    _set(pokes, unit, CARGO, [0 if item >= ORE_FIRST else item for item in pokes[UNIT_TABLE][at:at + 4]])


DRAWN_CASES = 1200
# the pinned cases (STATUS, "Mutation rerun, 2026-12-04"), appended after the drawn ones (which hash the same): a locked
# click whose load succeeds, ore ORE_FIRST in the hold taken out, a carried unit put on one of the astronef's turrets'
# hexes, a carried barge put back on its own hex (turned or not)
PINS = ("locked_load", "hold_ore_first", "turret_hex", "barge_back")
PIN_CASES = 6
PIN_TRIES = 400                                       # drawn cases tried per pinned kind
UNIT_LIST_STRIDE, HOLD_COUNTS, TURRETS_STRIDE, CARRIED_FACING = 0x50, 0x2aaa4, 6, 0x2b1ce
CRAB, TANK, BARGE_FIRST, BARGE_END = 5, 1, 0x31, 0x35
RECT_BYTES = 10


def _drawn(rng, shift):
    """the drawn cases' stream: batch 66's cases on an astronef, its scroll, the forced-scroll flags, `locked`"""
    for args, pokes in transporter_click(rng, shift, ASTRONEF, ASTRONEF_PANEL_IDS, _cargos, typed_share=1):
        refs = pokes[REFS]
        carried = int.from_bytes(refs[2:4], "big")
        if 0 < carried < ORE_FIRST:
            _no_ore_aboard(pokes, carried)
        elif carried >= ORE_FIRST:
            player = pokes[G["current_player"] + shift][1]
            kinds = bytearray(pokes[PLAYER_KIND + shift] if PLAYER_KIND + shift in pokes else bytes(10))
            kinds[2 * player:2 * player + 2] = word(1)
            pokes[PLAYER_KIND + shift] = bytes(kinds)
        force = rng.random()
        pokes.update({REFS: refs + word(rng.choice((0, 0, 1, rng.randrange(HOLD_LIST_LAST + 2), HOLD_LIST_LAST))),
                      FORCE_SCROLL_DOWN + shift: word(1 if force < 0.05 else 0), FORCE_SCROLL_UP + shift: word(1 if 0.05 <= force < 0.1 else 0)})
        unit_ref, carried_ref, panel_x, panel_y, x, y = args
        yield [unit_ref, carried_ref, SCROLL_REF, panel_x, panel_y, x, y, rng.choice((0, 0, 0, 1))], pokes


def _rect(pokes, button):
    """a point inside panel button `button` of the case's rect table, or None"""
    table = pokes[RECTS]
    for at in range(0, len(table) - 2, RECT_BYTES):
        rid, left, _, top, _ = (int.from_bytes(table[at + 2 * k:at + 2 * k + 2], "big") for k in range(5))
        if rid == button:
            return left + 3, top + 2
    return None


def _pin(rng, shift, kind, args, pokes):
    """a drawn case turned into pinned case `kind`, or None when it cannot be"""
    unit_ref, carried_ref, scroll_ref, panel_x, panel_y, x, y, _ = args
    refs = bytearray(pokes[REFS])
    unit = int.from_bytes(refs[0:2], "big")
    player = pokes[G["current_player"] + shift][1]
    slot = pokes[UNIT_TABLE][unit * RECORD + SLOT]
    hold = UNIT_LISTS + slot * UNIT_LIST_STRIDE
    locked, carried = 0, 0
    if kind in ("locked_load", "hold_ore_first"):     # a hold entry clicked, the list at its top
        entry = rng.randrange(4)
        point = _rect(pokes, entry)
        if hold not in pokes or not point:
            return None
        x, y = point
        refs[4:6] = word(0)
        members = bytearray(pokes[hold])
        if kind == "locked_load":                     # a carried crab takes the entry's tank: the entry leaves the list
            locked, carried, member = 1, rng.randrange(1, UNITS), rng.randrange(1, UNITS)
            if carried == member or carried == unit or member == unit:
                return None
            _set(pokes, carried, OWNER, [player])
            _set(pokes, carried, TYPE, [CRAB])
            _set(pokes, carried, CARGO, [0, 0, 0, 0])
            _set(pokes, member, TYPE, [TANK])
            members[entry] = member
        else:
            members[entry] = ORE_FIRST
        pokes[hold] = bytes(members)
        counts = bytearray(pokes.get(HOLD_COUNTS + shift, bytes(10)))
        counts[2 * slot:2 * slot + 2] = word(sum(1 for m in members if m))
        pokes[HOLD_COUNTS + shift] = bytes(counts)
    elif kind in ("turret_hex", "barge_back"):        # a board click with a unit in hand
        origin = int.from_bytes(pokes[G["view_col"] + shift], "big")
        x, y = rng.randrange(40, 280), rng.randrange(40, 180)
        col, row = _hex_at(pokes, x, y, origin, shift)
        if not (0 <= col < BOARD_COLS and 0 <= row < BOARD_ROWS) or _rect_hit(pokes, x, y):
            return None
        if kind == "turret_hex":
            carried = rng.randrange(1, UNITS)
            turrets = pokes[G["player_turrets"] + shift]
            turret = int.from_bytes(turrets[slot * TURRETS_STRIDE + 2 * rng.randrange(3):][:2], "big")
            if not turret or carried in (turret, unit):
                return None
            _no_ore_aboard(pokes, carried)
            _set(pokes, turret, COL, [col, row])
        else:
            carried = rng.choice((BARGE_FIRST, BARGE_FIRST + 1, BARGE_END - 1))
            facing = pokes[UNIT_TABLE][carried * RECORD + FACING]
            units = bytearray(pokes[UNIT_MAP])        # the ground around clear, so the barge's two hexes can take it
            ground = [c * BOARD_ROWS + r for c in range(col - 1, col + 2) for r in range(row - 1, row + 2)
                      if 0 <= c < BOARD_COLS and 0 <= r < BOARD_ROWS]
            for hx in ground:
                units[hx] = 0
            pokes[UNIT_MAP] = bytes(units)
            _clear(pokes, ground)
            pokes.update({CARRIED_FROM + shift: word(0), CARRIED_ROW + shift: word(row) + word(col),
                          CARRIED_FACING + shift: word(facing if rng.random() < 0.5 else (facing + 1) % 6)})
            _no_ore_aboard(pokes, carried)
    refs[2:4] = word(carried)
    pokes[REFS] = bytes(refs)
    return [unit_ref, carried_ref, scroll_ref, panel_x, panel_y, x, y, locked], pokes


def _rect_hit(pokes, x, y):
    table = pokes[RECTS]
    for at in range(0, len(table) - 2, RECT_BYTES):
        rid, left, right, top, bottom = (int.from_bytes(table[at + 2 * k:at + 2 * k + 2], "big") for k in range(5))
        if rid != 0xffff and left <= x <= right and top <= y <= bottom:
            return True
    return False


@case("handle_astronef_click", count=DRAWN_CASES + PIN_CASES * len(PINS), poison=False, max_insns=20_000_000, shards=2)
def handle_astronef_click(rng, shift):
    """the drawn cases, then PIN_CASES of each pinned kind (made from further drawn cases)"""
    stream = _drawn(rng, shift)
    for _ in range(DRAWN_CASES):
        yield next(stream)
    for kind in PINS:
        made = 0
        for _ in range(PIN_TRIES):                    # bounded: a kind the scenes cannot stage yields fewer cases
            if made == PIN_CASES:
                break
            pinned = _pin(rng, shift, kind, *next(stream))
            if pinned:
                made += 1
                yield pinned
