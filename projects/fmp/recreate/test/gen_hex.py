"""Case generators for the hex geometry (src/hex.c, game.c, board_setup.c)."""
from recreate_kit.batch.cases import case
from world import BOARD_COLS, BOARD_ROWS, word, world

OUT = 0x60000                         # scratch for screen_to_hex's two results
EDGES = (-1, 0, 1, BOARD_ROWS - 1, BOARD_ROWS, BOARD_COLS - 1, BOARD_COLS, -0x8000, 0x7fff)


def _coordinate(rng):
    return rng.choice((rng.randrange(-3, BOARD_COLS + 3), rng.choice(EDGES), rng.randrange(-0x8000, 0x8000)))


def _view(rng, shift):
    state, pokes = world(rng, shift)
    return state, {state.g("view_col"): word(rng.randrange(-2, 30)), state.g("view_row"): word(rng.randrange(-2, 16))}


@case("hex_screen_x")
def hex_screen_x(rng, shift):
    while True:
        yield [_coordinate(rng), _coordinate(rng)], _view(rng, shift)[1]


@case("hex_screen_y")
def hex_screen_y(rng, shift):
    while True:
        yield [_coordinate(rng)], _view(rng, shift)[1]


@case("center_view_on")
def center_view_on(rng, shift):
    while True:
        yield [_coordinate(rng), _coordinate(rng)], _view(rng, shift)[1]


@case("hex_distance", count=400)
def hex_distance(rng, shift):
    while True:
        yield [_coordinate(rng) if rng.random() < 0.2 else rng.randrange(BOARD_COLS) for _ in range(4)], {}


@case("screen_to_hex", count=400)
def screen_to_hex(rng, shift):
    while True:
        x = rng.choice((rng.randrange(-40, 360), rng.randrange(-0x8000, 0x8000)))
        y = rng.choice((rng.randrange(-30, 250), rng.randrange(-0x8000, 0x8000)))
        origin = rng.randrange(-2, 30)
        yield [x, y, OUT, OUT + 2, origin], {**_view(rng, shift)[1], OUT: bytes(rng.randrange(256) for _ in range(4))}


@case("vector_octant")
def vector_octant(rng, shift):
    while True:
        yield [rng.choice((0, 1, -1, rng.randrange(-0x8000, 0x8000))) for _ in range(2)], {}


@case("terrain_class")
def terrain_class(rng, shift):
    while True:
        yield [rng.choice((rng.randrange(0x40), rng.randrange(-0x80, 0x100)))], {}


@case("hex_on_board", count=400)
def hex_on_board(rng, shift):
    while True:
        yield [_coordinate(rng), _coordinate(rng)], {}
