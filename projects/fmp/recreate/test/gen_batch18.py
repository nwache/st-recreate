"""Case generators for batch 18: the 8x8 font renderer and the text colours."""
from recreate_kit.batch.cases import case
from world import long, word

SCREEN, FONT, FONT_SPAN = 0x80000, 0x60000, 0x8000   # glyph offsets are signed words: noise either side
FONT_PTR, TEXT_OPAQUE, TEXT_DOUBLE_HEIGHT = 0x2a604, 0x2a608, 0x27292
INK_PLANES, CLIP_TOP_OFFSET = 0x2728a, 0x27294        # ink then paper bytes; top then bottom offsets
ROW = 160


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


@case("draw_char_at", count=400)
def draw_char_at(rng, shift):
    while True:
        top = rng.choice((0, rng.randrange(0, 120)))
        bottom = rng.choice((200, rng.randrange(top + 1, 201)))
        pokes = {SCREEN: _noise(rng, 32000 + 2 * ROW), FONT - FONT_SPAN: _noise(rng, 2 * FONT_SPAN),
                 FONT_PTR + shift: long(FONT),
                 TEXT_OPAQUE + shift: word(rng.choice((0, 0, 1, 0x100))),
                 TEXT_DOUBLE_HEIGHT + shift: word(rng.choice((0, 0, 1))),
                 INK_PLANES + shift: bytes(rng.choice((0, 0xff, rng.randrange(256))) for _ in range(8)),
                 CLIP_TOP_OFFSET + shift: long(top * ROW) + long(bottom * ROW)}
        x = rng.choice((rng.randrange(0, 312), rng.randrange(0, 320, 8), rng.randrange(-8, 0), rng.randrange(0, 16)))
        y = rng.choice((rng.randrange(0, 192), top - rng.randrange(0, 16), bottom - rng.randrange(0, 16), rng.randrange(-3, 0)))
        if rng.random() < 0.2:                   # a row exactly on a clip line: only the first group's start can be
            x, y = rng.randrange(0, 16), rng.choice((top, bottom)) - rng.randrange(0, 8)
        ch = rng.choice((rng.randrange(0x20, 0x80), rng.randrange(0, 0x20), 0x1f, 0x20, rng.randrange(0x80, 0x100),
                         rng.randrange(0x100, 0x1000), rng.randrange(0x1000, 0x10000)))   # past 0x1000: a negative glyph offset
        yield [x, y, SCREEN, ch], pokes


@case("set_text_colours", count=40)
def set_text_colours(rng, shift):
    while True:
        yield [rng.randrange(-4, 20), rng.randrange(-4, 20)], {}
