"""Case generators for batch 19: the number and text drawers on draw_char_at."""
from recreate_kit.batch.cases import case
from gen_batch18 import FONT, FONT_PTR, FONT_SPAN, ROW, SCREEN
from world import long, word

SCREEN_BACK, TURN_NUMBER, CLIP_TOP_OFFSET = 0x2ab70, 0x2abd8, 0x27294
VIEW_ROW = 0x2ab6c                       # then VIEW_COL: hex_screen_x/y's view origin
TEXT = 0x50000


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


def _screen(rng, shift):
    return {SCREEN_BACK + shift: long(SCREEN), SCREEN: _noise(rng, 32000 + 2 * ROW), FONT - FONT_SPAN: _noise(rng, 2 * FONT_SPAN),
            FONT_PTR + shift: long(FONT), CLIP_TOP_OFFSET + shift: long(0) + long(200 * ROW)}


@case("draw_two_digits", count=60)
def draw_two_digits(rng, shift):
    while True:
        value = rng.choice((rng.randrange(0, 100), rng.randrange(-200, 0), rng.randrange(100, 400), 0, 9, 10, 99, 100))
        yield [rng.randrange(0, 300), rng.randrange(0, 190), value], _screen(rng, shift)


@case("draw_turn_number", count=40)
def draw_turn_number(rng, shift):
    while True:
        pokes = _screen(rng, shift)
        pokes[TURN_NUMBER + shift] = word(rng.choice((rng.randrange(1, 26), 0, rng.randrange(-30, 0), rng.randrange(100, 300))))
        yield [rng.randrange(0, 300), rng.randrange(0, 190)], pokes


@case("draw_hex_number", count=150)
def draw_hex_number(rng, shift):
    while True:
        pokes = _screen(rng, shift)
        view_row = rng.randrange(0, 15)
        pokes[VIEW_ROW + shift] = word(view_row) + word(rng.randrange(0, 30))
        number = rng.choice((rng.randrange(0, 10), rng.randrange(10, 100), rng.randrange(-20, 0), rng.randrange(100, 200), 9, 10))
        col, row = rng.randrange(0, 37), rng.randrange(0, 24)
        if rng.random() < 0.3:                   # x = -16 (an odd column on the view's first row): the two-digit edge
            col, row = rng.randrange(1, 37, 2), view_row
        yield [number, col, row], pokes


def _text(rng):
    body = bytes(rng.choice((rng.randrange(0x20, 0x7f), rng.randrange(0x80, 0x100))) for _ in range(rng.randrange(0, 12)))
    return body.replace(b".", b"").replace(b"\0", b"") + rng.choice((b"\0", b".x\0"))


@case("draw_text_cells", count=60)
def draw_text_cells(rng, shift):
    while True:
        pokes = _screen(rng, shift)
        pokes[TEXT] = _text(rng)
        yield [rng.randrange(0, 30), rng.randrange(0, 190), rng.randrange(16), rng.randrange(16), TEXT], pokes


@case("draw_text_transparent", count=40)
def draw_text_transparent(rng, shift):
    while True:
        pokes = _screen(rng, shift)
        pokes[TEXT] = _text(rng)
        yield [rng.randrange(0, 280), rng.randrange(0, 190), rng.randrange(16), TEXT], pokes
