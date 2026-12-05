"""Case generators for batch 64: place_item_at, an item (a unit, or ore) put down at a hex of TURRET_RING_HEXES, or
into a unit of the player's standing there (batch 63's load_unit_into, batch 62's load_ore_into).

Worlds are batch 62's (world.py with batch 60's sound state; no poison pass). The target hex is often in the ring,
often empty and cleared to enterable flags, often a unit's of the player; the item often a barge (its hex ahead), a
pontoon or a crab carrying unit 2.
"""
from recreate_kit.batch.cases import case
from gen_batch62 import _set, _world
from world import (ASTRONEF, BARGE, BOARD_COLS, BOARD_ROWS, CARGO, CRAB, FACING, HEX_FLAGS, HEXES, LAYER, ORE_FIRST, OWNER, PONTOON,
                   RECORD, TYPE, UNIT_MAP, UNIT_TABLE, UNITS, word)

TURRET_RING = 0x2a99c
RING_ENTRIES = 19
HEAVY_CARGO_UNIT = 2
SUPER_TANK_ONLY_BIT = 0x4                     # in the super tank's barred bits (6), not the crab's (2)


def _flag(pokes, hx, value):
    flags = bytearray(pokes[HEX_FLAGS])
    flags[2 * hx:2 * hx + 2] = word(value)
    pokes[HEX_FLAGS] = bytes(flags)


def _clear(pokes, hexes):
    flags = bytearray(pokes[HEX_FLAGS])
    for hx in hexes:
        flags[2 * hx:2 * hx + 2] = word(0)
    pokes[HEX_FLAGS] = bytes(flags)


@case("place_item_at", count=800, poison=False, max_insns=20_000_000)
def place_item_at(rng, shift):
    while True:
        state, pokes = _world(rng, shift)
        player = rng.randint(1, 4)
        item = rng.choice((rng.randrange(1, UNITS), rng.randrange(1, UNITS), rng.randrange(ORE_FIRST, 0x100)))
        if item < UNITS:
            kind = rng.random()
            if kind < 0.25:
                _set(pokes, item, TYPE, [BARGE])
                _set(pokes, item, FACING, [rng.randrange(6)])
            elif kind < 0.4:
                _set(pokes, item, TYPE, [PONTOON])
            elif kind < 0.55:
                _set(pokes, item, TYPE, [CRAB])
                _set(pokes, item, CARGO, rng.choice(([HEAVY_CARGO_UNIT, 0], [0, HEAVY_CARGO_UNIT], [0, 0], [3, 0])))
            elif kind < 0.7:                          # unit 2 aboard something else: only a crab takes the heavy mask
                _set(pokes, item, CARGO, [HEAVY_CARGO_UNIT, 0])
        if item < UNITS:                              # at most one ore aboard: a hold build plays sfx_01 per ore, and a
            at = item * RECORD + CARGO                # second would wait for the first (no IRQ ends it)
            cargo = list(pokes[UNIT_TABLE][at:at + 4])
            ores = [n for n, c in enumerate(cargo) if c >= ORE_FIRST]
            for n in ores[1:]:
                cargo[n] = 0
            _set(pokes, item, CARGO, cargo)
        empty = [hx for hx in range(HEXES) if not state.unit_map[hx]]
        occupied = [hx for hx in range(HEXES) if 0 < state.unit_map[hx] < UNITS]
        pick = rng.random()
        target = rng.choice(empty) if pick < 0.5 else rng.choice(occupied) if pick < 0.85 else rng.randrange(HEXES)
        if rng.random() < 0.6:                        # enterable: the hex, and the hexes around it for a barge
            col, row = divmod(target, BOARD_ROWS)
            around = [c * BOARD_ROWS + r for c in range(col - 1, col + 2) for r in range(row - 1, row + 2)
                      if 0 <= c < BOARD_COLS and 0 <= r < BOARD_ROWS]
            _clear(pokes, around if rng.random() < 0.7 else [target])
            if rng.random() < 0.5:                    # one bit only: 4 bars a super tank (and a heavy crab) but no crab
                _flag(pokes, target, rng.choice((SUPER_TANK_ONLY_BIT, SUPER_TANK_ONLY_BIT, 0x2, 0x1)))
        if rng.random() < 0.15:                       # ore 0xF0 itself on the hex: the occupant bound
            pokes[UNIT_MAP] = pokes[UNIT_MAP][:target] + bytes([ORE_FIRST]) + pokes[UNIT_MAP][target + 1:]
        if rng.random() < 0.4:                        # record 0 the player's: an empty hex must not load into it
            _set(pokes, 0, OWNER, [player])
            _set(pokes, 0, TYPE, [rng.choice((CRAB, BARGE, LAYER, ASTRONEF))])
        occupant = pokes[UNIT_MAP][target]
        if 0 < occupant < UNITS and rng.random() < 0.6:
            _set(pokes, occupant, OWNER, [player])
        ring = [rng.randrange(HEXES) for _ in range(rng.randrange(RING_ENTRIES - 1))]
        if rng.random() < 0.85:
            ring.insert(rng.randrange(len(ring) + 1), target)
        pokes[TURRET_RING + shift] = b"".join(word(hx // BOARD_ROWS) + word(hx % BOARD_ROWS) for hx in ring) + word(0xffff)
        yield list(divmod(target, BOARD_ROWS)) + [item, rng.randrange(UNITS), player], pokes
