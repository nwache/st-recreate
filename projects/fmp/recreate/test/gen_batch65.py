"""Case generators for batch 65: apply_tide (the tide's map made current, then batch 61's draw_tide_banner) and
end_unit_action (the carried item put back down, batch 64's place_item_at, or loaded back, batch 63's
load_unit_into / batch 62's load_ore_into).

Sound state as batch 60 (nothing playing; no poison pass); a built unit carries at most one ore (batch 62).
"""
from itertools import count

from recreate_kit.batch.cases import case
from gen_batch9 import _cursor
from gen_batch12 import _noise
from gen_batch28 import ORDER_X, ORDER_Y
from gen_batch33 import MAP
from gen_batch38 import FRONT, SCREEN_FRONT
from gen_batch61 import _board
from gen_batch62 import _set, _world
from gen_batch64 import TURRET_RING
from world import BOARD_ROWS, CARGO, G, HEXES, ORE_FIRST, OWNER, RECORD, UNIT_TABLE, UNITS, long, word

TIDE, MAP_NORMAL, MAP_LOW, MAP_HIGH = 0x2ab5a, 0x2ab5c, 0x2ab64, 0x2ab68
MAP_COPIES = (MAP, MAP + 0x400, MAP + 0x800)      # one terrain each pointer: MAP_CURRENT tells which was taken
ACTION_MODE, MODE_MOVE = 0x2ae36, 2
SELECTED_UNIT, CARRIED_ITEM, CARRIED_FROM, CARRIED_ROW = 0x2ae50, 0x2ae52, 0x2aef4, 0x2aef6   # CARRIED_COL after the row
DISCARD_UNITS = range(0x2d, 0x31)


@case("apply_tide", count=6, poison=False, max_insns=150_000_000)
def apply_tide(rng, shift):
    """each tide in turn (3: high, as any value past low), rising or not; the banner as batch 61 draws it"""
    tides = (0, 1, 2, 3)
    for n in count():
        pokes = _board(rng, shift)
        order = list(range(256))
        rng.shuffle(order)
        pokes.update({SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000 + 320),
                      ORDER_X + shift: bytes(m & 15 for m in order), ORDER_Y + shift: bytes(m >> 4 for m in order),
                      TIDE + shift: word(tides[n % len(tides)])})
        for copy in MAP_COPIES[1:]:
            pokes[copy] = pokes[MAP]
        for pointer, copy in zip((MAP_NORMAL, MAP_LOW, MAP_HIGH), MAP_COPIES):
            pokes[pointer + shift] = long(copy)
        yield [rng.choice((0, 1, 0x100))], pokes


def _one_ore(pokes, unit):
    at = unit * RECORD + CARGO
    cargo, seen = list(pokes[UNIT_TABLE][at:at + 4]), False
    for n, item in enumerate(cargo):
        if item >= ORE_FIRST:
            cargo[n], seen = (0 if seen else item), True
    _set(pokes, unit, CARGO, cargo)


@case("end_unit_action", count=300, poison=False, max_insns=20_000_000)
def end_unit_action(rng, shift):
    """move mode mostly, a selection and an item mostly; taken off the board (its hex in the ring, often the item's
    own) or out of a unit; the discard units among the selections"""
    while True:
        state, pokes = _world(rng, shift)
        pokes.update(_cursor(rng, shift))
        selected = rng.choice((rng.randrange(1, UNITS), rng.choice(DISCARD_UNITS), 0))
        carried = rng.choice((rng.randrange(1, UNITS), rng.randrange(ORE_FIRST, 0x100), 0, rng.randrange(1, UNITS), ORE_FIRST))
        if 0 < carried < UNITS:
            _one_ore(pokes, carried)
        target = rng.choice([hx for hx in range(HEXES) if not state.unit_map[hx]] or [0]) if rng.random() < 0.6 else rng.randrange(HEXES)
        col, row = divmod(target, BOARD_ROWS)
        ring = [rng.randrange(HEXES) for _ in range(rng.randrange(8))] + ([target] if rng.random() < 0.8 else [])
        pokes[TURRET_RING + shift] = b"".join(word(hx // BOARD_ROWS) + word(hx % BOARD_ROWS) for hx in ring) + word(0xffff)
        if selected and rng.random() < 0.5:
            _set(pokes, selected, OWNER, [pokes[G["current_player"] + shift][1]])
        pokes.update({ACTION_MODE + shift: word(rng.choice((MODE_MOVE, MODE_MOVE, MODE_MOVE, 1, 0x102))),
                      SELECTED_UNIT + shift: word(selected), CARRIED_ITEM + shift: word(carried),
                      CARRIED_FROM + shift: word(rng.choice((0, 0, rng.randrange(1, UNITS)))),
                      CARRIED_ROW + shift: word(row) + word(col)})
        yield [], pokes
