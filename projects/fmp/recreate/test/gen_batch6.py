"""Case generators for batch 6: hex_step, random16, hex_flags_clear and the neighbour scans built on them."""
from recreate_kit.batch.cases import case
from world import (ASTRONEF, BARGE, BOARD_COLS, BOARD_ROWS, COL, CRAB, DESTROYED, FLAGS, HEX_FLAGS, HEXES,
                   LANDING_ZONE_MAP, PLAYERS, RECORD, ROW, TANK, TURRET, TYPE, UNIT_TABLE, UNITS, UNIT_MAP, G, word,
                   world)

OUT = 0x60000                          # scratch: a hex list, a result word
COL_AT, ROW_AT = 0x61000, 0x61010      # hex_step's two words
RANDOM_HIGH, RANDOM_LOW = 0x2a15a, 0x2a15c
HEX_MOUNTAIN = 0x04
EDGES = (0, 1, BOARD_COLS - 2, BOARD_COLS - 1)


def _hex(rng):
    """A board hex, the edges often."""
    return (rng.choice((rng.randrange(BOARD_COLS), rng.choice(EDGES))),
            rng.choice((rng.randrange(BOARD_ROWS), 0, 1, BOARD_ROWS - 2, BOARD_ROWS - 1)))


def _zones(rng):
    """A landing_zone_map of a few blobs (players 1-4 and a stray value), like the game's, not noise."""
    zones = bytearray(HEXES)
    for _ in range(rng.randint(0, 6)):
        owner, col, row, radius = rng.choice((1, 2, 3, 4, 7)), rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS), rng.randint(1, 4)
        for c in range(max(0, col - radius), min(BOARD_COLS, col + radius + 1)):
            for r in range(max(0, row - radius), min(BOARD_ROWS, row + radius + 1)):
                zones[c * BOARD_ROWS + r] = owner
    return {LANDING_ZONE_MAP: bytes(zones)}


def _unit_on(state, hexes, rng):
    """A unit standing on one of `hexes` (board indices), or None."""
    units = [state.unit_map[h] for h in hexes if 0 < state.unit_map[h] < 0xf0]
    return rng.choice(units) if units else None


@case("hex_step", count=300)
def hex_step(rng, shift):
    while True:
        col, row = rng.choice(((rng.randrange(-2, 40), rng.randrange(-2, 27)), (rng.randrange(-0x8000, 0x8000), 5)))
        direction = rng.choice((0, 1, 2, 3, 4, 5, rng.choice((-1, 6, 7))))
        if rng.random() < 0.1:                                       # one word for both: the update order shows
            yield [COL_AT, COL_AT, direction], {COL_AT: word(col)}
        else:
            yield [COL_AT, ROW_AT, direction], {COL_AT: word(col), ROW_AT: word(row)}


@case("hex_direction_to", count=300)
def hex_direction_to(rng, shift):
    while True:
        col, row = _hex(rng)
        to_col, to_row = col + rng.randint(-1, 1), row + rng.randint(-1, 1)
        yield [col, row, to_col, to_row], {}


@case("hex_flags_clear", count=300)
def hex_flags_clear(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        col, row = rng.choice((_hex(rng), (rng.randrange(-0x8000, 0x8000), rng.randrange(-0x8000, 0x8000))))
        yield [col, row, rng.choice((0, 1, 2, 4, 0x10, 0xf0, rng.randrange(0x10000)))], pokes


@case("random16", count=200)
def random16(rng, shift):
    while True:
        yield [], {RANDOM_HIGH + shift: word(rng.choice((0, 0xffff, rng.randrange(0x10000)))),
                   RANDOM_LOW + shift: word(rng.choice((0, 1, 0x2000, 0x4000, 0x6000, rng.randrange(0x10000))))}


@case("randomize_tides", count=60)
def randomize_tides(rng, shift):
    while True:
        yield [], {RANDOM_HIGH + shift: word(rng.randrange(0x10000)), RANDOM_LOW + shift: word(rng.randrange(0x10000))}


@case("collect_neighbour_hexes", count=300)
def collect_neighbour_hexes(rng, shift):
    while True:
        col, row = _hex(rng)
        skip = rng.choice(((-1, -1), (col + rng.randint(-1, 1), row + rng.randint(-1, 1)), _hex(rng)))
        yield [col, row, skip[0], skip[1], OUT], {}


@case("neighbour_list", count=200)
def neighbour_list(rng, shift):
    while True:
        col, row = _hex(rng)
        yield [col, row, OUT], {}


@case("unit_neighbour_hexes", count=300)
def unit_neighbour_hexes(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        kinds = [state.units(unit_type=t) for t in (BARGE, TURRET, ASTRONEF, TANK)]
        pick = rng.choice([k for k in kinds if k] or [[1]])
        yield [UNIT_TABLE + rng.choice(pick) * RECORD, OUT, rng.choice((0, 1, 1, 2))], pokes


@case("update_unit_stuck_flags", count=200)
def update_unit_stuck_flags(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes[0x290ee + shift] = b"".join(word(rng.choice((0, 1, 2, 4, 8, 0x100, rng.randrange(0x10000)))) for _ in range(10))
        yield [rng.choice((rng.randint(1, 4), 0, 0x101))], pokes


@case("update_others_stuck_flags", count=100)
def update_others_stuck_flags(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        yield [rng.randint(1, 4)], pokes


@case("check_coast_hex", count=300)
def check_coast_hex(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update(_zones(rng))
        col, row = _hex(rng)
        yield [col, row, rng.choice((1, 2, 3, 4, 7, 0x101))], pokes


@case("hex_touches_land", count=300)
def hex_touches_land(rng, shift):
    while True:
        col, row = _hex(rng)
        yield [col, row], world(rng, shift)[1]


@case("hex_touches_zone", count=300)
def hex_touches_zone(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update(_zones(rng))
        col, row = _hex(rng)
        yield [col, row, rng.choice((1, 2, 3, 4, 0x101))], pokes


@case("clear_zone_overlay", count=30, max_insns=2_000_000)
def clear_zone_overlay(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update(_zones(rng))
        yield [rng.choice((1, 2, 3, 4, 0x101))], pokes


@case("build_zone_overlay", count=30, max_insns=2_000_000)
def build_zone_overlay(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update(_zones(rng))
        yield [], pokes


@case("count_adjacent_combat_units", count=300)
def count_adjacent_combat_units(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        col, row = _hex(rng)
        if not (col >= 1 and row < (col & 1) + BOARD_ROWS - 2):      # direction 0 off the board: see the C
            continue
        player = rng.choice((state.current_player, rng.randint(1, 4), 0x101))
        if rng.random() < 0.4:                                       # an edge hex with a ready unit of the player
            col, row = rng.choice(((1, 0), (2, 0), (rng.randrange(1, BOARD_COLS), 0), (BOARD_COLS - 1, rng.randrange(1, 20))))
            unit_map, table = bytearray(pokes[UNIT_MAP]), bytearray(pokes[UNIT_TABLE])
            for c in (col - 1, col, col + 1):                        # every neighbour, so the re-tested one holds it too
                for r in (row - 1, row, row + 1):
                    if (c, r) != (col, row) and 0 <= c < BOARD_COLS and 0 <= r < BOARD_ROWS and rng.random() < 0.6:
                        unit = rng.randrange(1, 0x51)
                        unit_map[c * BOARD_ROWS + r] = unit
                        table[unit * RECORD:unit * RECORD + 5] = bytes((player & 0xff, rng.randint(1, 4),
                                                                       rng.randint(TANK, TURRET), 0, 2))
            pokes[UNIT_MAP], pokes[UNIT_TABLE] = bytes(unit_map), bytes(table)
        yield [player, col, row, OUT], pokes


def _mountain_tanks(rng, state, pokes):
    """Mountains under some tanks and their neighbours, so the PENALTY rule has pairs to find."""
    flags = bytearray(pokes[HEX_FLAGS])
    for unit in state.units(unit_type=TANK):
        if rng.random() < 0.6:
            hx = state.records[unit][COL] * BOARD_ROWS + state.records[unit][ROW]
            for h in (hx, hx - 1, hx + 1, hx - BOARD_ROWS, hx + BOARD_ROWS):
                if 0 <= h < HEXES and rng.random() < 0.7:
                    flags[2 * h + 1] |= HEX_MOUNTAIN
    for _ in range(rng.randint(0, 6)):                               # tanks moved next to each other
        tanks = state.units(unit_type=TANK)
        if len(tanks) < 2:
            break
        a, b = rng.sample(tanks, 2)
        hx = state.records[a][COL] * BOARD_ROWS + state.records[a][ROW] + 1
        if 0 <= hx < HEXES and not state.unit_map[hx] and state.records[a][ROW] < BOARD_ROWS - 1:
            old = state.records[b][COL] * BOARD_ROWS + state.records[b][ROW]
            if state.unit_map[old] == b:
                state.unit_map[old] = 0
            state.unit_map[hx] = b
            state.records[b][COL], state.records[b][ROW] = divmod(hx, BOARD_ROWS)
            state.records[b][0] = state.records[a][0]
            flags[2 * hx + 1] |= HEX_MOUNTAIN
            flags[2 * (hx - 1) + 1] |= HEX_MOUNTAIN
    pokes[HEX_FLAGS] = bytes(flags)
    pokes[UNIT_TABLE] = b"".join(bytes(r) for r in state.records) + state.past_table
    pokes[UNIT_MAP] = bytes(state.unit_map)
    return pokes


@case("has_adjacent_mountain_tank", count=300)
def has_adjacent_mountain_tank(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes = _mountain_tanks(rng, state, pokes)
        tanks = state.units(unit_type=TANK)
        if tanks and rng.random() < 0.7:
            unit = rng.choice(tanks)
            col, row = state.records[unit][COL] + rng.randint(-1, 1), state.records[unit][ROW] + rng.randint(-1, 1)
            player = state.records[unit][0]
        else:
            (col, row), player = _hex(rng), rng.randint(1, 4)
        yield [col, row, rng.choice((player, player, 0x100 + player))], pokes


@case("check_mountain_tanks", count=100, max_insns=2_000_000)
def check_mountain_tanks(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes = _mountain_tanks(rng, state, pokes)
        yield [rng.choice((rng.randint(1, 4), 0x101)), rng.choice((0, 1, 2))], pokes


@case("sum_take_off_cost", count=100)
def sum_take_off_cost(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        for p in PLAYERS:                                            # some astronefs captured by the current player
            if rng.random() < 0.3:
                state.records[state.astronef[p]][0] = state.current_player
            for turret in state.turrets[p]:
                state.records[turret][FLAGS] = rng.choice((DESTROYED, 2, 2))
        pokes[UNIT_TABLE] = b"".join(bytes(r) for r in state.records) + state.past_table
        yield [], pokes


@case("orient_astronef", count=200)
def orient_astronef(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        astronef = state.astronef[rng.choice(list(PLAYERS))]
        col, row = state.records[astronef][COL], state.records[astronef][ROW]
        if rng.random() < 0.6:                                       # turrets, units or ore around it
            unit_map = bytearray(pokes[UNIT_MAP])
            for c in (col - 1, col, col + 1):
                for r in (row - 1, row, row + 1):
                    if (c, r) != (col, row) and 0 <= c < BOARD_COLS and 0 <= r < BOARD_ROWS and rng.random() < 0.5:
                        unit_map[c * BOARD_ROWS + r] = rng.choice(state.turrets[1] + [rng.randrange(1, UNITS), 0xf3])
            pokes[UNIT_MAP] = bytes(unit_map)
        yield [UNIT_TABLE + astronef * RECORD], pokes


@case("find_capturable_astronef", count=300)
def find_capturable_astronef(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        for p in PLAYERS:                                            # turrets destroyed, so some astronefs can be taken
            if rng.random() < 0.5:
                for turret in state.turrets[p]:
                    state.records[turret][FLAGS] = DESTROYED
        pokes[UNIT_TABLE] = b"".join(bytes(r) for r in state.records) + state.past_table
        target = rng.choice([state.astronef[p] for p in PLAYERS] + [t for p in PLAYERS for t in state.turrets[p]])
        rec = state.records[target]
        col, row = (rec[COL] + rng.randint(-1, 1), rec[ROW] + rng.randint(-1, 1)) if rng.random() < 0.8 else _hex(rng)
        yield [col, row], pokes


@case("change_unit_owner", count=150)
def change_unit_owner(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        carriers = state.units(unit_type=CRAB) + state.units(unit_type=BARGE)
        unit = rng.choice(carriers) if carriers and rng.random() < 0.6 else rng.randrange(1, UNITS)
        player = rng.randint(1, 4)
        yield [UNIT_TABLE + unit * RECORD, player, rng.choice((player, rng.randint(1, 5)))], pokes
