"""Case generators for batch 23: a score row and the landing marker."""
from recreate_kit.batch.cases import case
from gen_batch16 import BANK, _bank
from gen_batch19 import _screen
from world import long, word, world

BANK_POINTERS = (0x2ad56, 0x2b1b8, 0x2b108, 0x2b10c, 0x2b114, 0x2b126)   # emblems, astronef, ore, units, shot, cadre
OWNER_AT_START = 0x2ae42


def _scene(rng, shift):
    state, pokes = world(rng, shift)
    pokes.update(_screen(rng, shift))
    pokes[BANK] = _bank(rng)
    pokes.update({pointer + shift: long(BANK) for pointer in BANK_POINTERS})
    return state, pokes


@case("draw_score_row", count=80, max_insns=4_000_000)
def draw_score_row(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes[OWNER_AT_START + shift] = b"".join(word(rng.randrange(0, 5)) for _ in range(5))
        units, ore = rng.choice(((rng.randrange(0, 60), rng.randrange(0, 40)), (34, 33), (35, 33), (0, 0), (100, 1), (50, 25), (40, 80), (100, 50)))
        yield [rng.randrange(1, 5), rng.randrange(0, 160), units, ore], pokes


@case("draw_landing_marker", count=60, max_insns=2_000_000)
def draw_landing_marker(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        yield [rng.randrange(-20, 300), rng.randrange(-20, 190), rng.choice((0, 0, 1, 0x100)), rng.randrange(1, 85)], pokes
