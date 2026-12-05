"""Case generators for batch 50: the mouse cursor's VBL routine and its drawer (on batch 9's cursor state)."""
from recreate_kit.batch.cases import case
from gen_batch9 import CURSOR, SCREEN_FRONT, SRC, DST, _cursor
from world import long, word

CURSOR_SHAPE, SHAPE = 0x2a3a0, 0x50000
CURSOR_X, CURSOR_DRAWN_X, CURSOR_DRAWN_SCREEN, CURSOR_VISIBLE = 0x2a26e, 0x2a26a, 0x2a272, 0x2a276
MOUSE_X = 0x2a1ac


def _shape(rng, shift, pokes):
    """a cursor shape: 16 data words, 16 mask words"""
    pokes[SHAPE] = bytes(rng.choice((0, 0xff, rng.randrange(256))) for _ in range(64))
    pokes[CURSOR_SHAPE + shift] = long(SHAPE)
    return pokes


@case("draw_cursor_sprite", count=150)
def draw_cursor_sprite(rng, shift):
    """any row count (none when negative), any shift, plane masks all, none, or any"""
    while True:
        pokes = _shape(rng, shift, _cursor(rng, shift))
        yield [rng.choice((0xffffffff, 0xffff, 0, 0xffff0000, rng.randrange(1 << 32)))], pokes


@case("mouse_cursor_vbl", count=150)
def mouse_cursor_vbl(rng, shift):
    """hidden, or shown: the mouse where it was drawn (on the front screen or not), or moved -- near the right
    edge (its plane masks) and the bottom (fewer rows) now and then"""
    while True:
        pokes = _shape(rng, shift, _cursor(rng, shift))
        state = bytearray(pokes[CURSOR + shift])
        state[14] = rng.choice((0, 0xff, 0xff, 0xff))            # CURSOR_VISIBLE
        drawn_x, drawn_y = int.from_bytes(state[2:4], "big"), int.from_bytes(state[4:6], "big")
        if rng.random() < 0.3:                   # the mouse where the cursor was drawn
            x, y = drawn_x, drawn_y
        else:
            x = rng.choice((rng.randrange(304), rng.randrange(300, 320), 304, 305, 319))
            y = rng.choice((rng.randrange(184), rng.randrange(180, 200), 184, 185, 199))
        pokes[CURSOR + shift] = bytes(state)
        pokes[MOUSE_X + shift] = word(x) + word(y)
        pokes[SCREEN_FRONT + shift] = long(rng.choice((SRC, DST, int.from_bytes(state[10:14], "big"))))
        pokes[DST] = bytes(rng.randrange(256) for _ in range(32000))
        yield [], pokes
