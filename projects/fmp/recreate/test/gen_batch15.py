"""Case generators for batch 15: fill_rect and set_clip_x."""
from recreate_kit.batch.cases import case
from world import long, word

SCREEN, SCREEN_BACK = 0x80000, 0x2ab70
CLIP = 0x2a6e0                          # y_min, y_max, x_min, x_max


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


def _window(rng, shift):
    """The default window (0..319, 0..199), now and then a narrower one."""
    if rng.random() < 0.5:
        return {CLIP + shift: word(0) + word(199) + word(0) + word(319)}
    y_min, x_min = rng.randrange(0, 150), rng.randrange(0, 250)
    return {CLIP + shift: word(y_min) + word(rng.randrange(y_min, 200)) + word(x_min) + word(rng.randrange(x_min, 320))}


@case("fill_rect", count=300, max_insns=2_000_000)
def fill_rect(rng, shift):
    while True:
        x0 = rng.choice((rng.randrange(-20, 330), rng.randrange(0, 320, 16), rng.randrange(0, 320, 16) + 15))
        x1 = rng.choice((x0, x0 + rng.randrange(-2, 20), x0 + rng.randrange(0, 330), rng.randrange(0, 340), (x0 | 15) + 1))
        y0 = rng.choice((rng.randrange(-10, 210), 0, 199))
        y1 = rng.choice((y0, y0 + rng.randrange(-2, 10), y0 + rng.randrange(0, 210)))   # x1 == x0 / y1 == y0: refused
        colour = rng.choice((rng.randrange(16), 0, 15))
        pokes = {SCREEN_BACK + shift: long(SCREEN), SCREEN: _noise(rng, 32000 + 320), **_window(rng, shift)}
        yield [x0, y0, x1, y1, colour], pokes


@case("set_clip_x", count=20)
def set_clip_x(rng, shift):
    while True:
        yield [rng.randrange(-0x8000, 0x8000), rng.randrange(-0x8000, 0x8000)], {}
