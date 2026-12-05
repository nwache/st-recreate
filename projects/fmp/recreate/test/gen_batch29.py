"""Case generators for batch 29: draw_hline, set_mouse_cursor_shape, set_action_mode."""
from recreate_kit.batch.cases import case
from gen_batch15 import SCREEN, SCREEN_BACK, _noise, _window
from world import long


@case("draw_hline", count=300, max_insns=2_000_000)
def draw_hline(rng, shift):
    while True:
        x0 = rng.choice((rng.randrange(-20, 330), rng.randrange(0, 320, 16), rng.randrange(0, 320, 16) + 15))
        x1 = rng.choice((x0, x0 + rng.randrange(-2, 20), x0 + rng.randrange(0, 330), rng.randrange(0, 340), (x0 | 15) + 1))
        y = rng.choice((rng.randrange(-10, 210), 0, 199, -1, 200))       # the row is clamped, never refused
        pokes = {SCREEN_BACK + shift: long(SCREEN), SCREEN: _noise(rng, 32000 + 320), **_window(rng, shift)}
        yield [x0, y, x1, rng.choice((rng.randrange(16), 0, 15))], pokes


CURSOR_SHAPE, SAMPLE = 0x2a3a0, 0x2ab8a       # the cursor's shape pointer; the sample player's words from here


@case("set_mouse_cursor_shape", count=40)
def set_mouse_cursor_shape(rng, shift):
    while True:
        yield [rng.choice((-1, 0, 1, 2, 3, rng.randrange(1, 10), -2, -5)), rng.randrange(1 << 32)], {   # below -1: below the table
            CURSOR_SHAPE + shift: long(rng.randrange(1 << 32))}


@case("set_action_mode", count=40)
def set_action_mode(rng, shift):
    while True:
        yield [rng.randrange(0, 8)], {CURSOR_SHAPE + shift: long(rng.randrange(1 << 32)), SAMPLE + shift: _noise(rng, 8)}
