"""Case generators for batch 3's game-state functions (ai_plan, ai_tactics, game, board_setup, combat, setup)."""
from recreate_kit.batch.cases import case
from world import (BOARD_COLS, BOARD_ROWS, RECORD, UNIT_TABLE, UNITS, UNIT_LISTS, UNIT_LIST_STRIDE, ore_number_record, word,
                   world)

SCRATCH = 0x60000
OUT = 0x61000
SHOOTER_COLS, SHOOTER_ROWS = 0x2b678, 0x2b876
SAVED_POS = 0x2bb06
VIEW_GLOBALS = (0x2ad48, 0x2ad46, 0x2ae38, 0x2ae3a, 0x2ae3c, 0x2ae3e, 0x2abd2, 0x2abf8, 0x2ae40, 0x2ab6e, 0x2ab6c)
PLAYER_VIEW_STATE, PANEL_BUTTONS = 0x2ad8c, 0x2acba
TIMER = 0x2ae22                       # .. 0x2ae35: the turn timer's words and its countdown long
AI_COUNTERS = 0x2baf2


def _unit_address(rng):
    return UNIT_TABLE + rng.randrange(1, UNITS) * RECORD


def _random_words(rng, count, low=-0x8000, high=0x8000):
    return b"".join(word(rng.randrange(low, high)) for _ in range(count))


@case("move_unit_temp")
def move_unit_temp(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        pokes[SHOOTER_COLS + shift] = _random_words(rng, 0x40, 0, 0x100)
        pokes[SHOOTER_ROWS + shift] = _random_words(rng, 0x40, 0, 0x100)
        pokes[SAVED_POS + shift] = _random_words(rng, 4)
        yield [_unit_address(rng), rng.randrange(0x40)], pokes


@case("restore_unit_pos")
def restore_unit_pos(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        pokes[SAVED_POS + shift] = _random_words(rng, 4)
        yield [_unit_address(rng)], pokes


@case("ai_count_units_by_type")
def ai_count_units_by_type(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        pokes[AI_COUNTERS + shift] = _random_words(rng, 7)
        yield [rng.choice((0, 1, 2, 3, 4, 0x101))], pokes


@case("ai_take_off_cost")
def ai_take_off_cost(rng, shift):
    while True:
        yield [], world(rng, shift)[1]


@case("in_shot_range", count=400)
def in_shot_range(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
        yield [_unit_address(rng), col, row, col + rng.randrange(-4, 5), row + rng.randrange(-4, 5)], pokes


@case("unit_empty")
def unit_empty(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        yield [_unit_address(rng)], pokes


@case("hexes_within_3")
def hexes_within_3(rng, shift):
    while True:
        col = rng.choice((0, 1, BOARD_COLS - 1, rng.randrange(BOARD_COLS)))
        row = rng.choice((0, BOARD_ROWS - 1, rng.randrange(BOARD_ROWS)))
        yield [col, row, OUT], {OUT: bytes(rng.randrange(256) for _ in range(0xa0))}


def _view_world(rng, shift):
    _, pokes = world(rng, shift)
    for address in VIEW_GLOBALS:
        pokes[address + shift] = word(rng.randrange(-20, 300))
    pokes[PLAYER_VIEW_STATE + shift] = _random_words(rng, 12 * 5, -20, 300)
    return pokes


@case("save_player_state")
def save_player_state(rng, shift):
    while True:
        yield [rng.randrange(0, 5)], _view_world(rng, shift)


@case("load_player_view", count=100)
def load_player_view(rng, shift):
    while True:
        yield [rng.randrange(0, 5)], _view_world(rng, shift)


@case("start_turn_timer")
def start_turn_timer(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        pokes[TIMER + shift] = _random_words(rng, 10)
        pokes[TIMER + 6 + shift] = word(rng.choice((1, 2, 3, 5, rng.randrange(-3, 10))))   # time_limit
        yield [], pokes


@case("return_zero", count=10)
def return_zero(rng, shift):
    while True:
        yield [], {}


@case("fill_player_unit_list")
def fill_player_unit_list(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        for player in range(1, 5):                       # junk past where the new list will end
            pokes[UNIT_LISTS + player * UNIT_LIST_STRIDE] = bytes(rng.randrange(256) for _ in range(0x49))
        yield [rng.randrange(1, 5)], pokes


@case("hex_in_fire_range", count=400)
def hex_in_fire_range(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        unit = rng.randrange(1, UNITS)
        col, row = state.records[unit][6], state.records[unit][7]
        yield [unit, col + rng.randrange(-4, 5), row + rng.randrange(-4, 5)], pokes


@case("ready_shooter")
def ready_shooter(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        own = state.units(owner=state.current_player)        # half the time one of the current player's units
        unit = rng.choice(own) if own and rng.random() < 0.5 else rng.choice((0, 0xf0, 0x200, rng.randrange(1, UNITS)))
        yield [unit, rng.choice((0, 0, 1, 2, 3, 0x102))], {**pokes, **ore_number_record(state)}


@case("unit_at_screen")
def unit_at_screen(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        pokes[OUT] = bytes(rng.randrange(256) for _ in range(4))
        yield [rng.randrange(-20, 340), rng.randrange(-10, 230), OUT, OUT + 2, rng.randrange(0, 29)], pokes


@case("copy_sprite")
def copy_sprite(rng, shift):
    while True:
        width, height = rng.randrange(0, 5), rng.randrange(0, 20)
        sprite = bytes([width, height]) + bytes(rng.randrange(256) for _ in range(width * height * 8 + 8))
        yield [SCRATCH, OUT], {SCRATCH: sprite, OUT: bytes(rng.randrange(256) for _ in range(len(sprite) + 8))}
