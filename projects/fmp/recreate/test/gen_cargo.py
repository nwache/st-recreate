"""Case generators for cargo and landing helpers (actions.c, ai_turn.c, ai_plan.c, landing.c, board_setup.c)."""
from recreate_kit.batch.cases import case
from world import (CARGO, HEXES, LANDING_ZONE_MAP as ZONE_MAP_AT, ORE_FIRST, OWNER, RECORD, TYPE, UNIT_MAP, UNIT_TABLE,
                   UNITS, PONTOON, TANK, CRAB, word, world)

LIST = 0x60000


def _table(pokes):
    return bytearray(pokes[UNIT_TABLE])


def _unit_with_cargo(rng, shift):
    state, pokes = world(rng, shift)
    unit = rng.randrange(1, UNITS)
    if rng.random() < 0.6:
        table = _table(pokes)
        table[unit * RECORD + TYPE] = rng.choice((CRAB, CRAB, 6, 7, 7, TANK, 9))
        table[unit * RECORD + CARGO:unit * RECORD + CARGO + 4] = bytes(
            rng.choice((0, rng.randrange(1, 0x55), rng.randrange(ORE_FIRST, 0x100))) for _ in range(4))
        pokes[UNIT_TABLE] = bytes(table)
    return UNIT_TABLE + unit * RECORD, pokes


@case("barge_slots_for")
def barge_slots_for(rng, shift):
    while True:
        address, pokes = _unit_with_cargo(rng, shift)
        yield [address], pokes


for _name in ("transporter_full",):
    def _make(rng, shift):
        while True:
            address, pokes = _unit_with_cargo(rng, shift)
            yield [address], pokes
    case(_name)(_make)


@case("cargo_slot_of")
def cargo_slot_of(rng, shift):
    while True:
        address, pokes = _unit_with_cargo(rng, shift)
        cargo = pokes[UNIT_TABLE][address - UNIT_TABLE + CARGO:address - UNIT_TABLE + CARGO + 4]
        item = rng.choice((cargo[rng.randrange(4)], rng.randrange(0x100), 0, 0x100 + cargo[0]))
        yield [address, item], pokes


@case("hex_in_list")
def hex_in_list(rng, shift):
    while True:
        pairs = [(rng.randrange(37), rng.randrange(24)) for _ in range(rng.randrange(10))]
        data = b"".join(word(c) + word(r) for c, r in pairs) + word(rng.choice((-1, -0x8000))) + word(rng.randrange(24))
        col, row = rng.choice(pairs) if pairs and rng.random() < 0.6 else (rng.randrange(-2, 38), rng.randrange(-2, 26))
        yield [col, row, LIST], {LIST: data}


@case("rotate_barge")
def rotate_barge(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        yield [rng.choice((rng.randrange(0x2f, 0x37), rng.randrange(0x55), -1))], pokes


@case("landing_site_taken")
def landing_site_taken(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        yield [rng.randrange(-1, 16)], pokes


@case("clear_ore_in_zone")
def clear_ore_in_zone(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        player = rng.choice((0, 1, 2, 3, 4, 0x101))
        if rng.random() < 0.3:                          # the loop's bounds: ore in the zone on hex 0, and a
            zone, units = bytearray(pokes[ZONE_MAP_AT]), bytearray(pokes[UNIT_MAP])   # match just past the maps
            zone[0], units[0] = player & 0xff, rng.randrange(ORE_FIRST, 0x100)
            pokes[ZONE_MAP_AT], pokes[UNIT_MAP] = bytes(zone), bytes(units)
            pokes[ZONE_MAP_AT + HEXES] = bytes([player & 0xff])
            pokes[UNIT_MAP + HEXES] = bytes([rng.randrange(ORE_FIRST, 0x100)])
        yield [player], pokes


@case("init_hex_flags", count=40)
def init_hex_flags(rng, shift):
    while True:
        yield [], world(rng, shift)[1]


def _reserve_world(rng, shift):
    """A world whose reserve often overflows trim_reserve's caps (12 tanks, 3 crabs, 6 pontoons)."""
    state, pokes = world(rng, shift)
    table = _table(pokes)
    for unit in range(13, 0x51):
        if rng.random() < 0.5:
            table[unit * RECORD + OWNER] = 0
            table[unit * RECORD + TYPE] = rng.choice((TANK, TANK, CRAB, PONTOON, 3, 6))
    pokes[UNIT_TABLE] = bytes(table)
    return table, pokes


PAST_RESERVE_EVERY = 4      # one case in 4: the record past the table an unowned unit of a capped type (batch 132)


@case("trim_reserve")
def trim_reserve(rng, shift):
    """...and one case in PAST_RESERVE_EVERY the record past the table (World's past_table) an unowned tank, crab or
    pontoon: the walk stops at unit 84, so a walk one record long would remove it once its type is over the cap"""
    while True:
        table, pokes = _reserve_world(rng, shift)
        if rng.randrange(PAST_RESERVE_EVERY) == 0:
            table[UNITS * RECORD + OWNER] = 0
            table[UNITS * RECORD + TYPE] = rng.choice((TANK, CRAB, PONTOON))
            pokes[UNIT_TABLE] = bytes(table)
        yield [rng.choice((3, 3, 3, 0, 2, 4, 0x103))], pokes


@case("give_units", poison=False)            # it reads the owner bytes it writes: poisoned, no unit is free
def give_units(rng, shift):
    while True:
        table, pokes = _reserve_world(rng, shift)
        unit_type = rng.choice((TANK, CRAB, PONTOON, 3, 6, 7))
        available = sum(1 for u in range(1, UNITS) if table[u * RECORD + TYPE] == unit_type and not table[u * RECORD + OWNER])
        yield [rng.randint(0, available), unit_type, rng.randrange(1, 5)], pokes
