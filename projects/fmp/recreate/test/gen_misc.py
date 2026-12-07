"""Case generators for batch 3's small helpers (overview, disk, platform, ai_script, hex, ai_turn, actions,
scores)."""
from recreate_kit.batch.cases import case
from world import (BOARD_COLS, BOARD_ROWS, HEXES, ORE_FIRST, OWNER, RECORD, UNIT_MAP, UNIT_TABLE, UNITS,
                   long, word, world)
import ai_script_inputs as lists

SCRATCH = 0x60000
OUT = 0x61000
TIDE, MINIMAP = 0x2ab5a, 0x2b1d0
MOUSE_BUTTONS, LAST_KEY = 0x2a19c, 0x2a198
INPUT_BUTTONS_WAIT_PC, INPUT_KEY_WAIT_PC = 0x1954a, 0x19550   # wait_input_released's two reads (input_released_polled)


def input_release_sites(shift):
    """wait_input_released's wait sites, for a case whose run polls it (wait_click_or_4s's release, batch 118)"""
    return {INPUT_BUTTONS_WAIT_PC + shift, INPUT_KEY_WAIT_PC + shift}
SCROLL = dict(board_x=0x2ab52, board_y=0x2ab50, rows=0x2aee6, cols=0x2aee8, delay=0x29060)
SITE_CONFLICTS = 0x29780
ORE_ABOARD, GAME_OVER = 0x2aefa, 0x2ac14
AI_LIST_CHANGED = 0x2baf0


def _world(rng, shift):
    return world(rng, shift)[1]


@case("tide_colours")
def tide_colours(rng, shift):
    while True:
        pokes = _world(rng, shift)
        pokes[TIDE + shift] = word(rng.choice((0, 1, 2, 3, -1, 0x102)))
        pokes[MINIMAP + shift] = bytes(rng.randrange(256) for _ in range(8))
        yield [], pokes


@case("pak_entry")
def pak_entry(rng, shift):
    while True:
        offsets = b"".join(long(rng.randrange(0x10000)) for _ in range(8))
        yield [SCRATCH, rng.choice((0, 3, 7, rng.randrange(8)))], {SCRATCH: offsets}


@case("init_settings_record")
def init_settings_record(rng, shift):
    while True:
        yield [OUT, rng.choice((0, 0xf, rng.randrange(0x10000)))], {OUT: bytes(rng.randrange(256) for _ in range(0x110))}


def _input_state(rng, shift, released=False):
    pokes = _world(rng, shift)
    if released:
        pokes[MOUSE_BUTTONS + shift] = b"\0"
        pokes[LAST_KEY + shift] = bytes([rng.choice((0, 0x39, 0x10, 0x73))])
    else:
        pokes[MOUSE_BUTTONS + shift] = bytes([rng.choice((0, 0, 1, 2, 3))])
        pokes[LAST_KEY + shift] = bytes([rng.choice((0, 0x1c, 0x72, 0x0f, 0x39, rng.randrange(256)))])
    return pokes


@case("poll_select_input")
def poll_select_input(rng, shift):
    while True:
        yield [], _input_state(rng, shift)


@case("wait_select_released", count=40)
def wait_select_released(rng, shift):
    while True:                                          # only the released state: a press would never end here
        yield [], _input_state(rng, shift, released=True)


@case("edge_scroll", count=400)
def edge_scroll(rng, shift):
    while True:
        pokes = _world(rng, shift)
        pokes[SCROLL["board_x"] + shift] = word(rng.choice((0, 16, rng.randrange(-20, 40))))
        pokes[SCROLL["board_y"] + shift] = word(rng.choice((0, 8, rng.randrange(-20, 40))))
        pokes[SCROLL["delay"] + shift] = word(rng.choice((0, 3, 4, 5, rng.randrange(-3, 9))))
        pokes[SCROLL["rows"] + shift] = word(rng.randrange(-2, 3)) + word(rng.randrange(-2, 3))
        x = rng.choice((0, 1, 2, 317, 318, rng.randrange(-30, 360)))
        y = rng.choice((0, 1, 2, 197, 198, rng.randrange(-30, 240)))
        yield [x, y], pokes


@case("list_ore_hexes")
def list_ore_hexes(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        if rng.random() < 0.3:                           # ore on the corners and on even columns' row 23
            units = bytearray(pokes[UNIT_MAP])
            for hx in (0, BOARD_ROWS - 1, BOARD_ROWS, HEXES - 1, 2 * BOARD_ROWS + BOARD_ROWS - 1):
                units[hx] = rng.randrange(ORE_FIRST, 0x100)
            pokes[UNIT_MAP] = bytes(units)
        pokes[0x290f0 + shift] = word(rng.choice((0, 0x4000, rng.randrange(0x10000))))
        yield [OUT], pokes


@case("ai_command_done", poison=False)
def ai_command_done(rng, shift):
    while True:
        pokes = {lists.LIST: lists.command_list(rng, rng.choice((0, rng.randrange(0, 260))))}
        pokes[AI_LIST_CHANGED + shift] = word(rng.randrange(0x10000))
        yield [lists.LIST], pokes


@case("hexes_adjacent", count=400)
def hexes_adjacent(rng, shift):
    while True:
        col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
        yield [col, row, col + rng.randrange(-2, 3), row + rng.randrange(-2, 3)], {}


@case("nearby_site_taken")
def nearby_site_taken(rng, shift):
    while True:
        yield [rng.randrange(-1, 16)], _world(rng, shift)


@case("take_unit_from_reserve")
def take_unit_from_reserve(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        table = bytearray(pokes[UNIT_TABLE])
        for unit in range(13, 0x51):
            if rng.random() < 0.3:
                table[unit * RECORD + OWNER] = 0
        pokes[UNIT_TABLE] = bytes(table)
        builder = UNIT_TABLE + rng.randrange(1, UNITS) * RECORD
        yield [rng.choice((1, 3, 5, 6, 7, 8, 0x105)), builder], pokes


@case("score_count_ore")
def score_count_ore(rng, shift):
    while True:
        pokes = _world(rng, shift)
        pokes[ORE_ABOARD + shift] = b"".join(word(rng.randrange(-3, 40)) for _ in range(6))
        pokes[GAME_OVER + shift] = word(rng.choice((0, 0, 0, 1)))
        yield [rng.choice((0, 1, 2, 3, 4, 0x102))], pokes


@case("score_less", count=400)
def score_less(rng, shift):
    while True:
        rows = [[rng.randrange(5)] + [rng.choice((rng.randrange(6), rng.randrange(-0x8000, 0x8000))) for _ in range(3)]
                for _ in range(2)]
        if rng.random() < 0.4:
            rows[1][1:3] = rows[0][1:3]                  # ties down to the third field
        data = [b"".join(word(v) for v in row) for row in rows]
        yield [SCRATCH, SCRATCH + 8], {SCRATCH: data[0], SCRATCH + 8: data[1]}



