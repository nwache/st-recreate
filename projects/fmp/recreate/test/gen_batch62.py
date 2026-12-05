"""Case generators for batch 62: a unit set down on the board, ore loaded into a transporter, a unit built into an
astronef's hold -- the sfx_00 / sfx_04 / sfx_01 callers among the unit helpers.

Worlds are batch 7's (world.py), with batch 60's sound state (nothing playing, so no wait) and no poison pass.
"""
from recreate_kit.batch.cases import case
from gen_batch60 import _state as _sound
from world import (ASTRONEF, BARGE, BOAT, BOARD_ROWS, CARGO, CRAB, FLAGS, G, HEXES, LAYER, ORE_FIRST, PONTOON, RECORD, TYPE,
                   TURRET, UNIT_TABLE, UNITS, word, world)

LIST = 0x60400
LIST_SPAN = 0x48
STUCK = 0x01


def _world(rng, shift):
    state, pokes = world(rng, shift)
    pokes.update(_sound(rng, shift))
    pokes[G["ore_aboard"] + shift] = b"".join(word(rng.randrange(-5, 40)) for _ in range(6))
    return state, pokes


def _set(pokes, unit, offset, values):
    table = bytearray(pokes[UNIT_TABLE])
    at = unit * RECORD + offset
    table[at:at + len(values)] = bytes(values)
    pokes[UNIT_TABLE] = bytes(table)


def _cargo(rng):
    return [rng.choice((0, 0, rng.randrange(1, UNITS), rng.randrange(ORE_FIRST, 0x100))) for _ in range(4)]


@case("can_drop_at", count=200, poison=False, max_insns=20_000_000)
def can_drop_at(rng, shift):
    """a pontoon often (its occupant test and the tide), the hex often an empty one or a blocker's (an astronef's
    among them)"""
    while True:
        state, pokes = _world(rng, shift)
        unit = rng.randrange(1, UNITS)
        if rng.random() < 0.4:
            _set(pokes, unit, TYPE, [PONTOON])
        _set(pokes, 0, TYPE, [rng.choice((0, BARGE, ASTRONEF))])     # record 0: an empty hex must not read as its type
        empty = [hx for hx in range(HEXES) if not state.unit_map[hx]]
        blockers = [hx for hx in range(HEXES) if 0 < state.unit_map[hx] < UNITS
                    and state.records[state.unit_map[hx]][TYPE] in (BOAT, BARGE, TURRET, ASTRONEF)]
        pick = rng.random()
        hx = rng.choice(empty) if empty and pick < 0.5 else rng.choice(blockers) if blockers and pick < 0.8 else rng.randrange(HEXES)
        yield list(divmod(hx, BOARD_ROWS)) + [unit], pokes


@case("load_ore_into", count=200, poison=False, max_insns=20_000_000)
def load_ore_into(rng, shift):
    """every transporter type (and others), stuck or not, cargo slots full or free, on a human's or a computer's turn"""
    while True:
        _, pokes = _world(rng, shift)
        unit = rng.randrange(1, UNITS)
        _set(pokes, unit, TYPE, [rng.choice((TURRET, ASTRONEF, CRAB, CRAB, BARGE, BARGE, LAYER, LAYER, rng.randrange(1, 10)))])
        _set(pokes, unit, FLAGS, [rng.choice((0, 0, STUCK, rng.randrange(256)))])
        _set(pokes, unit, CARGO, rng.choice((_cargo(rng), [0, 0, 0, 0], [0xf1, 0xf2, 0xf3, 0xf4], [5, 0, 0, 0])))
        yield [rng.randrange(ORE_FIRST, 0x100), UNIT_TABLE + unit * RECORD], pokes


@case("build_unit", count=200, poison=False, max_insns=20_000_000)
def build_unit(rng, shift):
    """a unit with random cargo (units, crabs and layers among them, at most one ore: a second sfx_01 would wait
    for the first, and no IRQ ends it) built at a random index of a list"""
    while True:
        _, pokes = _world(rng, shift)
        unit = rng.randrange(1, UNITS)
        cargo = _cargo(rng)
        while sum(item >= ORE_FIRST for item in cargo) > 1:
            cargo = _cargo(rng)
        _set(pokes, unit, CARGO, cargo)
        for item in cargo:                      # some cargo units crabs or layers, which clear the next slot
            if 0 < item < UNITS and rng.random() < 0.5:
                _set(pokes, item, TYPE, [rng.choice((CRAB, LAYER))])
        length = rng.randrange(0, LIST_SPAN - 8)
        listed = bytes(rng.randrange(1, 256) for _ in range(length)) + bytes(LIST_SPAN - length)
        yield [LIST, unit, rng.randrange(0, LIST_SPAN - 8), rng.randrange(1, 5)], {**pokes, LIST: listed}
