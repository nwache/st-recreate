"""Case generators for batch 5 (crt0, actions, ai_tactics, board_setup, game, scores, disk, ai_plan, units)."""
from recreate_kit.batch.cases import case
from world import (ASTRONEF_UNITS, BOARD_COLS, BOARD_ROWS, CARRIED, FLAGS, FREE, OWNER, RECORD, TRANSPORTER, TYPE,
                   UNIT_TABLE, UNITS, G, word, world)
import struct

SRC, DST = 0x60000, 0x61000
OUT = 0x62000


def _world(rng, shift):
    return world(rng, shift)[1]


def _noise(rng, size):
    return bytes(rng.randrange(256) for _ in range(size))


@case("crt_memmove")
def crt_memmove(rng, shift):
    while True:
        src = SRC + rng.randrange(0x100)
        dst = rng.choice((src, src + rng.randrange(1, 40), src - rng.randrange(1, 40), DST))
        yield [src, dst, rng.choice((0, 1, rng.randrange(300)))], {SRC - 0x40: _noise(rng, 0x500), DST: _noise(rng, 0x200)}


@case("crt_memset")
def crt_memset(rng, shift):
    while True:
        yield [DST, rng.choice((0, 1, rng.randrange(300))), rng.randrange(-0x8000, 0x8000)], {DST: _noise(rng, 0x200)}


for _name in ("destroy_unit", "sink_unit"):
    def _make(rng, shift):
        while True:
            yield [rng.randrange(1, UNITS)], _world(rng, shift)
    case(_name)(_make)


@case("init_unit_table", count=40)
def init_unit_table(rng, shift):
    while True:
        yield [], _world(rng, shift)


@case("reset_game_state", count=40)
def reset_game_state(rng, shift):
    while True:
        yield [], _world(rng, shift)


@case("mark_fire_zone")
def mark_fire_zone(rng, shift):
    while True:
        yield [UNIT_TABLE + rng.randrange(1, UNITS) * RECORD], _world(rng, shift)


@case("hexes_in_range", count=300)
def hexes_in_range(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
        near = [(col + rng.randrange(-2, 3), row + rng.randrange(-2, 3)) for _ in range(2)]
        yield [col, row, *near[0], *near[1], rng.choice((0, 1, 2, 3, 4, 0x101))], pokes


@case("build_fire_coverage_map")
def build_fire_coverage_map(rng, shift):
    while True:
        yield [rng.choice((0, 1, 2, 3, 4)), OUT], {**_world(rng, shift), OUT: _noise(rng, 0x380)}


@case("apply_tide_to_board", count=60)
def apply_tide_to_board(rng, shift):
    while True:
        yield [], _world(rng, shift)


@case("compute_scores")
def compute_scores(rng, shift):
    while True:
        pokes = _world(rng, shift)
        pokes[G["game_over"] + shift] = word(rng.choice((0, 0, 1)))
        for address in (G["player_units_aboard"], G["player_ore_aboard"], G["ore_aboard"]):
            pokes[address + shift] = b"".join(word(rng.randrange(-5, 40)) for _ in range(6))
        yield [], pokes


for _name in ("pack_bytes", "unpack_bytes"):
    def _make(rng, shift):
        while True:
            size = rng.choice((0, 1, 2, 4, rng.randrange(200)))
            yield [SRC, DST, size], {SRC: _noise(rng, 0x200), DST: _noise(rng, 0x200)}
    case(_name)(_make)


def _with_passengers(rng, shift):
    """A world where some of the player's units ride in astronefs (transporter 0x51..0x54)."""
    state, pokes = world(rng, shift)
    table = bytearray(pokes[UNIT_TABLE])
    for unit in rng.sample(range(13, 0x51), 12):
        base = unit * RECORD
        if table[base + TYPE] in (1, 2, 3, 5, 6) and rng.random() < 0.6:
            table[base + FLAGS] = CARRIED | FREE
            struct.pack_into(">H", table, base + TRANSPORTER, rng.choice(list(ASTRONEF_UNITS)))
    pokes[UNIT_TABLE] = bytes(table)
    return state, pokes


@case("ai_find_shooters")
def ai_find_shooters(rng, shift):
    while True:
        state, pokes = _with_passengers(rng, shift)
        yield [rng.choice((1, 2, 3, 4, state.current_player)), OUT, rng.choice((0, 1))], {**pokes, OUT: _noise(rng, 2)}


@case("ai_find_carriers")
def ai_find_carriers(rng, shift):
    while True:
        state, pokes = _with_passengers(rng, shift)
        yield [rng.choice((1, 2, 3, 4)), OUT], {**pokes, OUT: _noise(rng, 2)}


@case("pick_up_at", count=100)
def pick_up_at(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        unit = rng.randrange(1, UNITS)
        col, row = (state.records[unit][6], state.records[unit][7]) if rng.random() < 0.7 else \
            (rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS))
        yield [col, row, rng.choice((state.records[unit][OWNER], 1, 2, 3, 4))], pokes
