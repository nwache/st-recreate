"""Case generators for batch 55: the sprite engine's blitter by its registers (catalog `regs`)."""
from recreate_kit.batch.cases import case
from gen_batch12 import _noise
from world import word

SCREEN, SPRITE = 0x80000, 0x58000
SPRITE_MASKS, SOURCE_SKIP = 0x2a6ec, 0x2a6e8         # left then right mask words; the source skip word
ROW, GROUP = 160, 8
OPAQUE = 0x4000


@case("blit_sprite_clipped", count=300)
def blit_sprite_clipped(rng, shift):
    """1-4 groups (one: the masks merged), 1-16 rows, shifts 0-15 as its callers make them (0: unshifted; 1-6 and
    7-15 take the original's two shifted paths), opaque or masked, edge masks and a source skip as the clipping
    caller leaves them"""
    while True:
        last_group, last_row = rng.randrange(4), rng.choice((0, rng.randrange(16)))
        pixel_shift = rng.choice((0, rng.randrange(1, 7), rng.randrange(7, 16), 6, 7))
        flags = rng.choice((0, OPAQUE)) | rng.choice((0, rng.randrange(1 << 32) & ~OPAQUE))
        dst = SCREEN + rng.randrange(0, 150) * ROW + rng.randrange(0, 15) * GROUP
        skip = rng.choice((0, 0, 8, 16, 24))
        masks = word(rng.choice((0xffff, rng.randrange(1 << 16)))) + word(rng.choice((0xffff, rng.randrange(1 << 16))))
        pokes = {SCREEN: _noise(rng, 32000), SPRITE: _noise(rng, (last_group + 2) * GROUP * 16 + 16 * skip),
                 SPRITE_MASKS + shift: masks, SOURCE_SKIP + shift: word(skip)}
        yield [dst, SPRITE, last_group, last_row, pixel_shift, flags], pokes
