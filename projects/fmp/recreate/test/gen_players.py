"""Case generators for per-player counters and turn bookkeeping (combat.c, setup.c, dialogs.c, panels.c,
pathfind.c, game.c, ai_tactics.c)."""
from recreate_kit.batch.cases import case
from world import BOARD_COLS, BOARD_ROWS, CRAB, OWNER, PONTOON, SLOT, TANK, TYPE, World, word, world

COST_MAP = 0x60000
HEXES = 0x61000
BEST = 0x61800
PLAYER_SLOT_USED = 0x2bad8
PLAYER_KIND = 0x2ab8c


def _world_only(name, count=200, players=None):
    def make(rng, shift):
        while True:
            _, pokes = world(rng, shift)
            yield ([rng.choice(players)] if players else []), pokes
    case(name, count=count)(make)


_world_only("count_turrets_left", players=(0, 1, 2, 3, 4))
_world_only("count_weather_layers", players=(0, 1, 2, 3, 4, 0x102))
_world_only("reset_shots", count=60)
_world_only("init_player_bits", count=20)
_world_only("record_astronef_owners")
_world_only("spend_action_point", count=60)


@case("count_reserve_units")
def count_reserve_units(rng, shift):
    """Random worlds; in a quarter, the reserve's only unowned tank, crab or pontoon at an edge of the table, unit 1
    or unit 84 (every other one given to player 1), so a walk one record short at either end misses it."""
    while True:
        state = World(rng, shift)
        if rng.random() < 0.25:
            for record in state.records[1:]:
                if record[TYPE] in (TANK, CRAB, PONTOON) and not record[OWNER]:
                    record[OWNER] = record[SLOT] = 1
            lone = state.records[rng.choice((1, len(state.records) - 1))]
            lone[OWNER] = lone[SLOT] = 0
            lone[TYPE] = rng.choice((TANK, CRAB, PONTOON))
        yield [], state.pokes()


@case("find_unit_of_type")
def find_unit_of_type(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        yield [rng.choice((0, 1, 2, 3, 4, 0x101)), rng.choice(range(1, 10))], pokes


@case("count_players")
def count_players(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        # four slots, then the word past them (setup_slot) set too, so a fifth slot read would count
        pokes[PLAYER_SLOT_USED + shift] = b"".join(word(rng.choice((0, 0, 1, 0x100))) for _ in range(5))
        yield [], pokes


@case("init_alliances")
def init_alliances(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        pokes[PLAYER_KIND + shift] = b"".join(word(rng.randrange(7)) for _ in range(5))
        yield [], pokes


RING_COL_DELTAS, RING_ROW_ODD, RING_ROW_EVEN, RING_ENTRIES = 0x29378, 0x293b0, 0x293d5, 37


def _signed(byte):
    return byte - 0x100 if byte & 0x80 else byte


@case("ring_direction", count=400)
def ring_direction(rng, shift):
    import harness
    image = harness.make_image()
    while True:
        if rng.random() < 0.1:                           # the hex the byte past each delta table names: a
            col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)   # 38th entry would match it
            rows = RING_ROW_ODD if col & 1 else RING_ROW_EVEN
            yield [col, row, col + _signed(image[RING_COL_DELTAS + RING_ENTRIES]),
                   row + _signed(image[rows + RING_ENTRIES])], {}
            continue
        col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
        to = (col + rng.randrange(-4, 5), row + rng.randrange(-4, 5)) if rng.random() < 0.8 else \
            (rng.randrange(-0x8000, 0x8000), rng.randrange(-5, 30))
        yield [col, row, *to], {}


@case("min_cost_hex")
def min_cost_hex(rng, shift):
    while True:
        costs = b"".join(word(rng.choice((32000, rng.randrange(0, 40), rng.randrange(-0x8000, 0x8000))))
                         for _ in range(BOARD_COLS * BOARD_ROWS))
        pairs = [(rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)) for _ in range(rng.randrange(12))]
        hexes = b"".join(word(c) + word(r) for c, r in pairs) + word(-1)
        yield [COST_MAP, HEXES, BEST], {COST_MAP: costs, HEXES: hexes, BEST: bytes(rng.randrange(256) for _ in range(4))}
