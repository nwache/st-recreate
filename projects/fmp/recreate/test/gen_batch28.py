"""Case generators for batch 28: the dissolve transition, the kind-5 computer's sinking of a human unit."""
import harness
from recreate_kit.batch.cases import case
from world import G, long, word, world

TO, FROM, SCREEN_BACK = 0x80000, 0x88000, 0x2ab70
ORDER_X, ORDER_Y = 0x2af08, 0x2b008
PLAYER_ACTIVE, PLAYER_KIND = 0x2ab80, 0x2ab8c


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


@case("dissolve_screen", count=3, max_insns=60_000_000)
def dissolve_screen(rng, shift):
    while True:
        order = list(range(256))
        rng.shuffle(order)
        # noise past both screens' ends too: a pixel copied from row 200 would show
        pokes = {TO: _noise(rng, 32000 + 320), FROM: _noise(rng, 32000 + 320), SCREEN_BACK + shift: long(0x90000),
                 ORDER_X + shift: bytes(n & 15 for n in order), ORDER_Y + shift: bytes(n >> 4 for n in order)}
        yield [TO, FROM], pokes


@case("ai_kind5_sink_human_unit", count=60, max_insns=8_000_000)
def ai_kind5_sink_human_unit(rng, shift):
    # one player, a human: the human count must include the last player (a loop one short finds none, picks player 0)
    for _ in range(3):
        state, pokes = world(rng, shift)
        pokes[harness.OS_RANDOM_VALUE] = long(rng.randrange(1 << 24) & ~3)
        pokes[G["num_players"] + shift] = word(1)
        pokes[PLAYER_ACTIVE + shift] = b"".join(word(v) for v in (0, 1, 0, 0, 0))
        pokes[PLAYER_KIND + shift] = bytes(10)
        yield [], pokes
    while True:
        state, pokes = world(rng, shift)
        value = rng.randrange(1 << 24) & ~3 if rng.random() < 0.8 else rng.randrange(1 << 24) | 1
        pokes[harness.OS_RANDOM_VALUE] = long(value)
        # with one Random value the victim is always player 1 (value & 3 + 1): make it a valid human, or have no
        # human at all, or the original's pick loops for ever
        humans = rng.random() < 0.7
        active = [0] + [1 if p <= state.num_players else 0 for p in range(1, 5)]
        kind = [0] + [0 if humans and p == 1 else rng.randrange(1, 7) for p in range(1, 5)]
        if humans:
            for p in range(2, 5):
                kind[p] = rng.choice((0, kind[p]))
        pokes[PLAYER_ACTIVE + shift] = b"".join(word(v) for v in active)
        pokes[PLAYER_KIND + shift] = b"".join(word(v) for v in kind)
        yield [], pokes
