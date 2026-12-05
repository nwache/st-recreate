"""Case generators for batch 10: the sprite engine (draw_sprite, draw_sprite_bottom)."""
from recreate_kit.batch.cases import case
from world import long, word

SCREEN = 0x80000                       # 32000 bytes, with room around for a sprite's carry group
BANK = 0x90000                         # the table; negative indices read the entries below it
ENTRIES = 12
CLIP = 0x2a6e0                         # y_min, y_max, x_min, x_max
SPRITE_MIRRORED, SPRITE_OPAQUE = 0x80, 0x4000


def _bank(rng):
    """ENTRIES sprites of 0-5 groups by 0-40 rows (0 now and then: the original returns early on it), random
    planes, the mirrored bit random; the table's entries at -ENTRIES..-1 point at the same sprites."""
    sprites, offsets, widths, at = b"", [], [], ENTRIES * 4
    for _ in range(ENTRIES):
        groups = rng.choice((1, 1, 2, 3, 4, 5, 0))
        rows = rng.choice((1, 8, 16, rng.randint(1, 40), 0))
        data = bytes(rng.choice((0, 0, 0xff, rng.randrange(256))) for _ in range(groups * rows * 8))
        sprite = bytes((groups | rng.choice((0, SPRITE_MIRRORED)), rows)) + data
        if len(sprite) & 1:
            sprite += b"\0"
        offsets.append(at + len(sprites))
        widths.append(groups * 16)
        sprites += sprite
    table = b"".join(long(o) for o in offsets)
    below = b"".join(long(o) for o in reversed(offsets))                   # entry -k at BANK - 4k
    return {BANK - ENTRIES * 4: below, BANK: table + sprites}, widths


def _clip(rng, shift):
    """(pokes, x_min, x_max): the image's window (x 0..319), a random one, or one narrower than a group."""
    roll = rng.random()
    if roll < 0.45:
        return {}, 0, 319
    y_min, x_min = rng.choice((0, rng.randrange(0, 100))), rng.choice((0, rng.randrange(0, 160)))
    x_max = rng.randrange(x_min + 1, 321) if roll < 0.8 else x_min + rng.randrange(1, 15)
    return {CLIP + shift: word(y_min) + word(rng.randrange(y_min + 1, 201)) + word(x_min) + word(x_max)}, x_min, x_max


def _sprite_case(rng, shift):
    n = rng.randrange(ENTRIES)
    index = rng.choice((n, n, n | SPRITE_OPAQUE, n | 0x8000, -1 - n, (n | 0xc000)))
    bank, widths = _bank(rng)
    clip, x_min, x_max = _clip(rng, shift)
    x = rng.choice((rng.randrange(-80, 330), rng.randrange(0, 320, 16), rng.randrange(296, 330), rng.randrange(-70, 10),
                    x_max - widths[n] + rng.randrange(4), x_min - rng.randrange(4),     # hugging a side by 0-3 px
                    (x_min & ~15) + rng.choice((0, 16)), x_min - rng.randrange(8)))    # group-aligned; across a narrow window
    y = rng.choice((rng.randrange(-45, 215), 0, 199, rng.randrange(-10, 10), rng.randrange(190, 210)))
    pokes = {**bank, **clip, SCREEN: bytes(rng.randrange(256) for _ in range(32000))}
    return [index, x, y, SCREEN, BANK], pokes


@case("draw_sprite", count=400, max_insns=1_000_000)
def draw_sprite(rng, shift):
    while True:
        yield _sprite_case(rng, shift)


@case("draw_sprite_bottom", count=300, max_insns=1_000_000)
def draw_sprite_bottom(rng, shift):
    while True:
        yield _sprite_case(rng, shift)
