"""Case generators for batch 5 (crt0, actions, ai_tactics, board_setup, game, scores, disk, ai_plan, units)."""
from recreate_kit.batch.cases import case
from world import (AI_COMMANDS, AI_COMMANDS_STRIDE, ASTRONEF_UNITS, BOARD_COLS, BOARD_ROWS, CARRIED, FLAGS, FREE, HEX_FLAGS, OWNER, RECORD, SUPER_TANK,
                   TANK, TRANSPORTER, TYPE, UNIT_TABLE, UNITS, G, PLAYERS, World, hex_index, word, world)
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
        pokes = _world(rng, shift)
        for player in PLAYERS:                           # each command list's first byte nonzero: the reset clears it
            pokes[AI_COMMANDS + player * AI_COMMANDS_STRIDE] = bytes([rng.randrange(1, 256), rng.randrange(1, 256)])
        yield [], pokes


@case("mark_fire_zone")
def mark_fire_zone(rng, shift):
    while True:
        yield [UNIT_TABLE + rng.randrange(1, UNITS) * RECORD], _world(rng, shift)


def _put(state, unit, hx, unit_type, owner):
    """unit `unit` made a free `unit_type` of `owner`, standing alone on hex `hx` (whatever stood there moved to a free
    hex, the unit's old hexes cleared), so the World's invariant holds: a unit on the board stands on its hex"""
    for old in range(len(state.unit_map)):
        if state.unit_map[old] == unit:
            state.unit_map[old] = 0
    other = state.unit_map[hx]
    state.unit_map[hx] = 0
    if 0 < other < UNITS:
        state._place(other, state._free_hex())
    state._place(unit, hx)
    record = state.records[unit]
    record[TYPE], record[OWNER], record[FLAGS] = unit_type, owner, FREE


def _on_board_units(state, owner):
    """the owner's units standing on the board"""
    return [u for u in state.units(owner=owner) if u in state.unit_map]


RING_FAR_EVERY = 4          # one case in 4: a super tank on ring entry 0 (batch 132)
RING_FIRST_COL = -3         # ring entry 0: column -3, row -2 from an odd column, -1 from an even one, distance 3


@case("hexes_in_range", count=300)
def hexes_in_range(rng, shift):
    """...and one case in RING_FAR_EVERY the asked player's super tank on the ring's first entry, the one hex only a
    range-3 unit reaches from its column"""
    while True:
        state = World(rng, shift)
        col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
        player = rng.choice((0, 1, 2, 3, 4, 0x101))
        if rng.randrange(RING_FAR_EVERY) == 0:
            player = rng.randint(1, state.num_players)
            col = rng.randrange(-RING_FIRST_COL, BOARD_COLS)
            far_col = col + RING_FIRST_COL
            far_row = row + (-2 if col & 1 else -1)
            units = _on_board_units(state, player)
            if units and 0 <= far_row and (far_col & 1) <= far_row < BOARD_ROWS - (far_col & 1):
                _put(state, rng.choice(units), hex_index(far_col, far_row), SUPER_TANK, player)
        near = [(col + rng.randrange(-2, 3), row + rng.randrange(-2, 3)) for _ in range(2)]
        yield [col, row, *near[0], *near[1], player], state.pokes()


@case("build_fire_coverage_map")
def build_fire_coverage_map(rng, shift):
    while True:
        yield [rng.choice((0, 1, 2, 3, 4)), OUT], {**_world(rng, shift), OUT: _noise(rng, 0x380)}


CORNER_EVERY = 4            # one case in 4: hex 0 covered twice by an active player (batch 132)


@case("apply_tide_to_board", count=60)
def apply_tide_to_board(rng, shift):
    """...and one case in CORNER_EVERY two of a player's tanks just below hex 0 (column 0, rows 1 and 2), the player
    active and hex 0 on the board, so hex 0 gets that player's bit -- the scan's first hex"""
    while True:
        state = World(rng, shift)
        corner = rng.randrange(CORNER_EVERY) == 0
        player = rng.randint(1, state.num_players)
        units = _on_board_units(state, player)
        if corner and len(units) >= 2:
            for unit, row in zip(rng.sample(units, 2), (1, 2)):
                _put(state, unit, hex_index(0, row), TANK, player)
        pokes = state.pokes()
        if corner:
            flags = bytearray(pokes[HEX_FLAGS])
            flags[0:2] = word(0)
            pokes[HEX_FLAGS] = bytes(flags)
            active = bytearray(pokes[state.g("player_active")])
            active[2 * player:2 * player + 2] = word(1)
            pokes[state.g("player_active")] = bytes(active)
        yield [], pokes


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


LAST_UNIT_CARRIER_EVERY = 4    # one case in 4: the table's last record an empty crab of the asked player (batch 141)
CRAB, CARGO = 5, 0xc


@case("ai_find_carriers")
def ai_find_carriers(rng, shift):
    """...and one case in LAST_UNIT_CARRIER_EVERY unit 84, the walk's last record, an empty crab of the asked player
    on the board, so a walk one record short shows"""
    while True:
        state, pokes = _with_passengers(rng, shift)
        player = rng.choice((1, 2, 3, 4))
        if rng.randrange(LAST_UNIT_CARRIER_EVERY) == 0:
            table = bytearray(pokes[UNIT_TABLE])
            last = (UNITS - 1) * RECORD
            table[last + OWNER], table[last + TYPE], table[last + FLAGS] = player, CRAB, FREE
            table[last + TRANSPORTER:last + TRANSPORTER + 2] = bytes(2)
            table[last + CARGO:last + CARGO + 4] = bytes(4)
            pokes[UNIT_TABLE] = bytes(table)
        yield [player, OUT], {**pokes, OUT: _noise(rng, 2)}


@case("pick_up_at", count=100)
def pick_up_at(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        unit = rng.randrange(1, UNITS)
        col, row = (state.records[unit][6], state.records[unit][7]) if rng.random() < 0.7 else \
            (rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS))
        yield [col, row, rng.choice((state.records[unit][OWNER], 1, 2, 3, 4))], pokes
