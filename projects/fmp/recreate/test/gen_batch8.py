"""Case generators for batch 8: the string library, the AI's move graphs, firing after a step, pointer moves."""
from recreate_kit.batch.cases import case
from gen_batch6 import _hex
from gen_batch7 import BIG, neighbours_of
from world import (BOARD_COLS, BOARD_ROWS, COL, HEXES, RECORD, ROW, TANK, TURRET, UNIT_MAP, UNIT_TABLE, UNITS, long,
                   word, world)

DST, SRC, OUT = 0x60000, 0x61000, 0x62000
GRAPHS = 0x63000                       # three (list_end, neighbours) pairs from here
GRAPH_STRIDE = 0x3000
AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS = 0x2b13e, 0x2b264
MOUSE_X, MOUSE_Y = 0x2a1ac, 0x2a1ae
MINIMAP_FRAME = 0x2bad0                # x, y, w, h words
BOARD_SCROLL_Y = 0x2ab50               # then BOARD_SCROLL_X


def _text(rng, length):
    return bytes(rng.randrange(1, 256) for _ in range(length)) + b"\0"


@case("crt_strncat", count=300)
def crt_strncat(rng, shift):
    while True:
        head, tail = _text(rng, rng.randrange(0, 20)), _text(rng, rng.randrange(0, 20))
        limit = rng.choice((1, 2, 5, len(tail) - 1, len(tail), len(tail) + 1, 0x7fff, rng.randrange(1, 30)))
        yield [DST, SRC, max(limit, 1)], {DST: head + bytes(rng.randrange(256) for _ in range(40)), SRC: tail}


@case("crt_strcat", count=100)
def crt_strcat(rng, shift):
    while True:
        yield [DST, SRC], {DST: _text(rng, rng.randrange(0, 20)) + bytes(40), SRC: _text(rng, rng.randrange(0, 20))}


@case("crt_strcpy", count=100)
def crt_strcpy(rng, shift):
    while True:
        yield [DST, SRC], {DST: bytes(rng.randrange(256) for _ in range(40)), SRC: _text(rng, rng.randrange(0, 30))}


@case("crt_strlen", count=100)
def crt_strlen(rng, shift):
    while True:
        yield [SRC], {SRC: _text(rng, rng.choice((0, 1, rng.randrange(0, 300))))}


@case("crt_memswap", count=100)
def crt_memswap(rng, shift):
    while True:
        count = rng.choice((0, 1, rng.randrange(0, 200)))
        yield [DST, SRC, count], {DST: bytes(rng.randrange(256) for _ in range(256)),
                                  SRC: bytes(rng.randrange(256) for _ in range(256))}


@case("ai_build_move_graphs", count=10, max_insns=BIG)
def ai_build_move_graphs(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        ends = [GRAPHS + k * 2 * GRAPH_STRIDE for k in range(3)]
        pokes[AI_GRAPH_LIST_ENDS + shift] = b"".join(long(e) for e in ends)
        pokes[AI_GRAPH_NEIGHBOURS + shift] = b"".join(long(e + GRAPH_STRIDE) for e in ends)
        yield [], pokes


@case("count_combat_units_next_to_pair", count=300)
def count_combat_units_next_to_pair(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        col, row = _hex(rng)
        if not (col >= 1 and row < (col & 1) + BOARD_ROWS - 2):      # direction 0 off the board: see the C
            continue
        nbs = neighbours_of(col, row)
        col2, row2 = divmod(rng.choice(nbs), BOARD_ROWS) if nbs and rng.random() < 0.8 else _hex(rng)
        player = rng.choice((state.current_player, rng.randint(1, 4), 0x101))
        if rng.random() < 0.6:                                       # ready units of the player around both hexes
            unit_map, table = bytearray(pokes[UNIT_MAP]), bytearray(pokes[UNIT_TABLE])
            for hx in neighbours_of(col, row) + neighbours_of(col2, row2):
                if rng.random() < 0.5:
                    unit = rng.randrange(1, 0x51)
                    unit_map[hx] = unit
                    table[unit * RECORD:unit * RECORD + 5] = bytes((player & 0xff, rng.randint(1, 4), rng.randint(TANK, TURRET), 0, 2))
            pokes[UNIT_MAP], pokes[UNIT_TABLE] = bytes(unit_map), bytes(table)
        yield [player, col, row, col2, row2, OUT], pokes


def _shot(rng, shift, pair):
    """A shooter of the current player, targets near it, a click near it, and the action points around the
    thresholds."""
    state, pokes = world(rng, shift)
    own = state.units(owner=state.current_player) or [rng.randrange(1, UNITS)]
    shooter = rng.choice(own)
    col, row = state.records[shooter][COL], state.records[shooter][ROW]
    targets = [u for u in range(1, UNITS) if abs(state.records[u][COL] - col) <= 4 and abs(state.records[u][ROW] - row) <= 4
               and u != shooter] or [rng.randrange(1, UNITS)]
    picks = [rng.choice(targets + [0xf0, 0xf3]) for _ in range(2)]
    hexes = [(state.records[t][COL], state.records[t][ROW]) if t < 0xf0 else (col + rng.randint(-3, 3), row + rng.randint(-3, 3))
             for t in picks]
    view_col, view_row = max(0, col - 4), max(0, row - 5)
    step_col, step_row = col + rng.randint(-1, 1), row + rng.randint(-1, 1)
    x = (step_row - view_row) * 32 - (16 if step_col & 1 else 0) + rng.randrange(4, 28)
    y = (step_col - view_col) * 24 + rng.randrange(0, 16)
    pokes[state.g("view_col")], pokes[state.g("view_row")] = word(view_col), word(view_row)
    pokes[state.g("action_points")] = word(rng.choice((1, 2, 3, 4, 5, 6, 10)))
    if pair:
        args = [picks[0], picks[1], 0, shooter, x, y, hexes[0][0], hexes[0][1], hexes[1][0], hexes[1][1], OUT]
    else:
        args = [picks[0], 0, shooter, x, y, hexes[0][0], hexes[0][1], OUT]
    return args, {**pokes, OUT: word(0x5555)}


@case("check_fire_single", count=400, max_insns=BIG)
def check_fire_single(rng, shift):
    while True:
        yield _shot(rng, shift, pair=False)


@case("check_fire_pair", count=400, max_insns=BIG)
def check_fire_pair(rng, shift):
    while True:
        yield _shot(rng, shift, pair=True)


@case("move_mouse_one_hex", count=300)
def move_mouse_one_hex(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes[MOUSE_X + shift] = word(rng.randrange(-10, 330))
        pokes[MOUSE_Y + shift] = word(rng.randrange(-10, 210))
        pokes[BOARD_SCROLL_Y + shift] = word(rng.randrange(-5, 20)) + word(rng.randrange(-5, 20))
        yield [rng.choice((0, 1, 2, 3, 4, 5, rng.choice((-1, 6))))], pokes


@case("minimap_click_to_view", count=300)
def minimap_click_to_view(rng, shift):
    while True:
        frame = word(rng.randrange(200)) + word(rng.randrange(200)) + word(rng.randrange(0, 60)) + word(rng.randrange(0, 60))
        yield [rng.choice((rng.randrange(-20, 200), rng.randrange(-0x8000, 0x8000))),
               rng.choice((rng.randrange(-20, 200), rng.randrange(-0x8000, 0x8000)))], {MINIMAP_FRAME + shift: frame}
