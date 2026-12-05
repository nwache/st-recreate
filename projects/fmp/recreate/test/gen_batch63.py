"""Case generators for batch 63: load_unit_into, a unit driven aboard a transporter (on batch 62's build_unit for
an astronef's hold, into world.py's hold lists).

Worlds are batch 62's (world.py with batch 60's sound state): at most one ore in the built unit's cargo, since a
second sfx_01 would wait for the first and no IRQ ends it. No poison pass.
"""
from recreate_kit.batch.cases import case
from gen_batch62 import STUCK, _cargo, _set, _world
from world import (ASTRONEF, BARGE, CARGO, CRAB, FLAGS, LAYER, ORE_FIRST, RECORD, TURRET, TYPE, UNIT_TABLE, UNITS)

SLOT = 1


@case("load_unit_into", count=300, poison=False, max_insns=20_000_000)
def load_unit_into(rng, shift):
    """every transporter type (and others), stuck or not, its cargo random, full or empty; every unit type, a crab or
    layer with cargo of its own"""
    while True:
        _, pokes = _world(rng, shift)
        transporter, unit = rng.sample(range(1, UNITS), 2)
        _set(pokes, transporter, TYPE, [rng.choice((TURRET, ASTRONEF, CRAB, CRAB, BARGE, BARGE, BARGE, LAYER, rng.randrange(1, 10)))])
        _set(pokes, transporter, FLAGS, [rng.choice((0, 0, 0, STUCK, rng.randrange(256)))])
        _set(pokes, transporter, CARGO, rng.choice((_cargo(rng), [0, 0, 0, 0], [0, 0, 0, 0], [5, 0, 0, 0], [5, 6, 0, 0])))
        _set(pokes, transporter, SLOT, [rng.randrange(1, 5)])
        _set(pokes, unit, TYPE, [rng.choice((1, 2, 8, CRAB, CRAB, LAYER, LAYER, rng.randrange(1, 10)))])
        cargo = _cargo(rng)
        while sum(item >= ORE_FIRST for item in cargo) > 1:
            cargo = _cargo(rng)
        _set(pokes, unit, CARGO, rng.choice((cargo, [0, 0, 0, 0], cargo[:1] + [0, 0, 0])))
        yield [unit, UNIT_TABLE + transporter * RECORD], pokes
