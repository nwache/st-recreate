"""Case generators for the editor's second batch: the emblem's pixels (set_emblem_pixel, get_emblem_pixel,
plot_emblem_pixel, fill_emblem_span, fill_emblem) and the zoomed grid (draw_zoom_grid)."""
from recreate_kit.batch.cases import case
from world import long, word
from gen_emblem1 import CLIP, SCREEN, SCREEN_BACK, SCREEN_BYTES

EMBLEM_BANK = 0x1571e                          # emblem_bank: the emblem's 600-byte bank
BANK = 0x8c000                                 # scratch: the bank, its sprite at +4 (main's layout); clear of the screen
                                               # (0x80000..0x87d00) and the sprite area, which are poked after it
SPRITE_AREA, SPRITE = 0x90000, 0x98000         # scratch: a sprite in the middle of 64 KB of noise -- the row offset
AREA_BYTES = 0x10000                           # is a signed word (its wrap included), so every row lands inside
EMBLEM_GROUPS, EMBLEM_HEIGHT = 2, 32           # main's emblem sprite: 32 x 32
GROUP_BYTES = 8


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


def _sprite(rng, width=None, height=None):
    """a sprite of noise pixels (width in 16-pixel groups) inside noise, so a stray store shows"""
    width = width or rng.choice((1, 2, 2, 3, rng.randrange(1, 256)))
    height = height or rng.randrange(1, 64)
    area = bytearray(rng.randbytes(AREA_BYTES))
    area[SPRITE - SPRITE_AREA:SPRITE - SPRITE_AREA + 2] = bytes((width, height))
    return {SPRITE_AREA: bytes(area)}


def _bank(rng, shift):
    """the emblem's bank as main sets it up (offset 4, then a 32 x 32 sprite), its pixels noise"""
    bank = long(4) + bytes((EMBLEM_GROUPS, EMBLEM_HEIGHT)) + _noise(rng, EMBLEM_GROUPS * GROUP_BYTES * EMBLEM_HEIGHT)
    return {EMBLEM_BANK + shift: long(BANK), BANK: bank}


def _point(rng):
    return (rng.choice((rng.randrange(0, 48), rng.randrange(-40, 80), 0, 15, 16, 31, rng.randrange(-0x8000, 0x8000))),
            rng.choice((rng.randrange(0, 40), rng.randrange(-10, 60), 0)))


@case("set_emblem_pixel", count=300)
def set_emblem_pixel(rng, shift):
    while True:
        x, y = _point(rng)
        pokes = _sprite(rng, width=None if abs(x) < 0x1000 else 1, height=None)
        if abs(x) >= 0x1000:                   # far groups: keep the store inside the scratch area
            x = rng.randrange(-40, 80)
        yield [SPRITE, x, y, rng.choice((rng.randrange(16), 0, 15, rng.randrange(-0x8000, 0x8000)))], pokes


@case("get_emblem_pixel", count=300)
def get_emblem_pixel(rng, shift):
    while True:
        x, y = _point(rng)
        if abs(x) >= 0x1000:
            x = rng.randrange(-40, 80)
        yield [SPRITE, x, y], _sprite(rng)


@case("plot_emblem_pixel", count=200)
def plot_emblem_pixel(rng, shift):
    while True:
        yield [rng.randrange(-8, 40), rng.randrange(-4, 36), rng.randrange(16)], _bank(rng, shift)


@case("fill_emblem_span", count=200, max_insns=400_000)
def fill_emblem_span(rng, shift):
    while True:
        x0, x1 = rng.randrange(-20, 60), rng.randrange(-20, 60)   # either order; never 0x7fff (the loop's x + 1 wraps)
        yield [SPRITE, x0, x1, rng.randrange(-4, 40), rng.randrange(16)], _sprite(rng)


@case("fill_emblem", count=40, max_insns=400_000)
def fill_emblem(rng, shift):
    while True:
        yield [rng.choice((0, 15, rng.randrange(16), rng.randrange(-0x8000, 0x8000)))], _bank(rng, shift)


@case("draw_zoom_grid", count=30, max_insns=8_000_000)
def draw_zoom_grid(rng, shift):
    """the grid at the editor's place (69, 6) or anywhere on the screen, the window now and then narrower"""
    while True:
        x, y = rng.choice(((69, 6), (rng.randrange(-20, 300), rng.randrange(-20, 180))))
        window = word(0) + word(199) + word(0) + word(319) if rng.random() < 0.7 else \
            word(rng.randrange(0, 100)) + word(rng.randrange(100, 200)) + word(rng.randrange(0, 160)) + word(rng.randrange(160, 320))
        yield [x, y], {**_bank(rng, shift), SCREEN_BACK + shift: long(SCREEN), CLIP + shift: window,
                       SCREEN: _noise(rng, SCREEN_BYTES)}
