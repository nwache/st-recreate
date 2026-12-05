"""Case generators for batch 54: the keyboard-mouse VBL routine (on batch 31's clamp box)."""
import itertools

from recreate_kit.batch.cases import case
from gen_batch31 import MOUSE_BOX, MOUSE_CLAMPED, MOUSE_X
from world import word

KEY_MOUSE_DIRECTION, KEY_MOUSE_SPEED = 0x2a1a0, 0x2a1aa


@case("ikbd_vbl", count=120)
def ikbd_vbl(rng, shift):
    """every direction in turn (junk in the high nibble), speeds 0-3 and past 15 (lsl.w clears), clamped or not"""
    directions = itertools.cycle(range(16))
    while True:
        x0, y0 = rng.randrange(0, 100), rng.randrange(0, 100)
        box = word(x0) + word(y0) + word(rng.randrange(x0, 320)) + word(rng.randrange(y0, 200))
        yield [], {MOUSE_CLAMPED + shift: bytes((rng.choice((0, 1, 0x80)),)), MOUSE_BOX + shift: box,
                   MOUSE_X + shift: word(rng.randrange(-20, 340)) + word(rng.randrange(-20, 220)),
                   KEY_MOUSE_DIRECTION + shift: bytes((rng.randrange(16) << 4 | next(directions),)),
                   KEY_MOUSE_SPEED + shift: word(rng.choice((0, 1, 2, 3, 15, 16, 63, 64, 65, rng.randrange(1 << 16))))}
