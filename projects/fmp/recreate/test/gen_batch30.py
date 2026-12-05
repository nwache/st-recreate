"""Case generators for batch 30: strip_extension and the minimap."""
from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from world import word

NAME, EXTENSION = 0x50000, 0x50100
MINIMAP_TIDE, SHOW_ZONES = 0x2b1d0, 0x2abd2
VIEW_STATE_C, VIEW_STATE_D, VIEW_STATE_F = 0x2ae3c, 0x2ae3e, 0x2ae40


@case("strip_extension", count=60)
def strip_extension(rng, shift):
    while True:
        stem = bytes(rng.choice(b"ABCxyz019_") for _ in range(rng.choice((0, 1, 8, rng.randrange(0, 12)))))
        tail = rng.choice((b"", b".FUL", b".", b".E.X"))
        yield [NAME, EXTENSION], {NAME: stem + tail + b"\0", EXTENSION: rng.choice((b"FUL\0", b"EMB\0", b"\0"))}


@case("draw_minimap", count=12, max_insns=60_000_000)
def draw_minimap(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes[MINIMAP_TIDE + shift] = word(rng.randrange(3))   # past 2 the original keeps a caller's register
        pokes[SHOW_ZONES + shift] = word(rng.choice((0, 0, 1)))
        pokes[VIEW_STATE_D + shift] = word(rng.choice((0, 1)))
        for address in (VIEW_STATE_C, VIEW_STATE_F):
            pokes[address + shift] = word(rng.choice((0xffff, rng.randrange(0x10000), 0)))
        yield [], pokes
