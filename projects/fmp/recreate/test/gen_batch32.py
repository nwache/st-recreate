"""Case generators for batch 32: draw_line, draw_rect, draw_hex_outline, flash_menu_button, the aligned tiles."""
from recreate_kit.batch.cases import case
from gen_batch9 import _cursor
from gen_batch15 import SCREEN, SCREEN_BACK, _noise, _window
from world import long

SCREEN_FRONT, FRONT = 0x2ab48, 0xa0000


def _coordinate(rng, low, high):
    return rng.choice((rng.randrange(low, high), rng.randrange(-60, 0), rng.randrange(low, high)))


def _screen(rng, shift):
    return {SCREEN_BACK + shift: long(SCREEN), SCREEN: _noise(rng, 32000), **_window(rng, shift)}


@case("draw_line", count=500, max_insns=2_000_000)
def draw_line(rng, shift):
    while True:
        x0, y0 = _coordinate(rng, -50, 380), _coordinate(rng, -50, 260)
        shape = rng.randrange(5)
        x1 = (x0, x0 + rng.randrange(-40, 40), _coordinate(rng, -50, 380), x0 + 1, x0)[shape]   # vertical, short, any, 45-ish
        y1 = (_coordinate(rng, -50, 260), y0 + rng.randrange(-40, 40), _coordinate(rng, -50, 260), y0 - 1, y0)[shape]
        yield [x0, y0, x1, y1, rng.choice((rng.randrange(16), 0, 15, rng.randrange(-40, 40)))], _screen(rng, shift)


@case("draw_rect", count=150, max_insns=3_000_000)
def draw_rect(rng, shift):
    while True:
        x0, y0 = rng.randrange(-20, 330), rng.randrange(-20, 210)
        yield [x0, y0, x0 + rng.randrange(-5, 120), y0 + rng.randrange(-5, 80), rng.randrange(16)], _screen(rng, shift)


@case("draw_hex_outline", count=150, max_insns=3_000_000)
def draw_hex_outline(rng, shift):
    while True:
        yield [rng.randrange(-30, 350), rng.randrange(-40, 210), rng.randrange(16)], _screen(rng, shift)


@case("flash_menu_button", count=40, max_insns=3_000_000)
def flash_menu_button(rng, shift):
    while True:
        pokes = {**_cursor(rng, shift), **_screen(rng, shift)}
        pokes.update({SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000)})
        yield [rng.randrange(6)], pokes


TILE_BANK, TILES = 0x90000, 6


def _tiles(rng, groups):
    """TILES tiles of `groups` groups by 32 rows, draw_sprite's header on each (the slow path reads it)"""
    offsets, data, at = [], b"", TILES * 4
    for _ in range(TILES):
        offsets.append(at + len(data))
        data += bytes((groups, 32)) + bytes(rng.choice((0, 0xff, rng.randrange(256))) for _ in range(groups * 32 * 8))
    return {TILE_BANK: b"".join(long(o) for o in offsets) + data}


def _tile_case(rng, shift, groups):
    x = rng.choice((rng.randrange(0, 320, 16), rng.randrange(0, 320, 16), rng.randrange(-20, 330)))
    y = rng.choice((rng.randrange(0, 170), rng.randrange(-10, 200), 0, 168, 169))   # 168 the last row that fits a 0..199 window
    return [rng.randrange(TILES), x, y, SCREEN, TILE_BANK], {**_screen(rng, shift), **_tiles(rng, groups)}


@case("draw_tile32_aligned", count=200, max_insns=2_000_000)
def draw_tile32_aligned(rng, shift):
    while True:
        yield _tile_case(rng, shift, 2)


@case("draw_tile16_aligned", count=200, max_insns=2_000_000)
def draw_tile16_aligned(rng, shift):
    while True:
        yield _tile_case(rng, shift, 1)
