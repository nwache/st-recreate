"""Case generators for batch 52: draw_char by its registers, gprintf's string loop (on batch 18's font state)."""
from recreate_kit.batch.cases import case
from gen_batch18 import CLIP_TOP_OFFSET, FONT, FONT_PTR, FONT_SPAN, INK_PLANES, ROW, SCREEN, TEXT_DOUBLE_HEIGHT, TEXT_OPAQUE, _noise
from world import long, word

TEXT = 0x50000


def _font_state(rng, shift):
    top = rng.choice((0, rng.randrange(0, 120)))
    bottom = rng.choice((200, rng.randrange(top + 1, 201)))
    return {SCREEN: _noise(rng, 32000 + 2 * ROW), FONT - FONT_SPAN: _noise(rng, 2 * FONT_SPAN), FONT_PTR + shift: long(FONT),
            TEXT_OPAQUE + shift: word(rng.choice((0, 0, 1, 0x100))), TEXT_DOUBLE_HEIGHT + shift: word(rng.choice((0, 0, 1))),
            INK_PLANES + shift: bytes(rng.choice((0, 0xff, rng.randrange(256))) for _ in range(8)),
            CLIP_TOP_OFFSET + shift: long(top * ROW) + long(bottom * ROW)}


def _x(rng):
    return rng.choice((rng.randrange(0, 312), rng.randrange(0, 320, 8), rng.randrange(-8, 0), rng.randrange(0, 16)))


@case("draw_char", count=300)
def draw_char(rng, shift):
    """printable characters, control characters (skipped), and words past a byte (the glyph index keeps them)"""
    while True:
        ch = rng.choice((rng.randrange(0x20, 0x80), rng.randrange(0, 0x20), 0x1f, 0x20, rng.randrange(0x80, 0x100),
                         rng.randrange(0x100, 0x1000)))
        yield [ch, SCREEN, FONT, _x(rng), rng.choice((rng.randrange(0, 192), rng.randrange(-3, 0)))], _font_state(rng, shift)


@case("gprintf_string", count=100)
def gprintf_string(rng, shift):
    """strings of printable, control and high-bit characters, empty, running off the right edge"""
    while True:
        pokes = _font_state(rng, shift)
        text = bytes(rng.choice((rng.randrange(0x20, 0x7f), rng.randrange(1, 0x20), rng.randrange(0x80, 0x100)))
                     for _ in range(rng.choice((0, 1, 5, 20))))
        pokes[TEXT] = text + b"\0"
        yield [TEXT, SCREEN, FONT, rng.choice((_x(rng), rng.randrange(250, 320))), rng.randrange(0, 192)], pokes
