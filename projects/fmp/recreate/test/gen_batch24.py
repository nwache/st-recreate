"""Case generators for batch 24: the status panel."""
from recreate_kit.batch.cases import case
from gen_batch16 import BANK
from gen_batch23 import _scene
from world import long, word

PANEL_BUTTONS, ASTRONEFS_OWNED, OWNED_SLOTS = 0x2abf8, 0x2abfe, 0x2ad5a
TIMER, POINTS = 0x2ae26, (0x2ae62, 0x2abfc, 0x2abfa)  # the timer's words; the action points' other terms
TURN_NUMBER, BANKS, CURRENT_PLAYER = 0x2abd8, (0x2b118, 0x2b122), 0x2ab74


@case("draw_status_panel", count=60, max_insns=4_000_000)
def draw_status_panel(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes.update({pointer + shift: long(BANK) for pointer in BANKS})
        pokes[PANEL_BUTTONS + shift] = word(rng.choice((0, 1, 2, 3)))
        pokes[ASTRONEFS_OWNED + shift] = b"".join(word(rng.choice((0, 1, 2, 3, 4))) for _ in range(5))
        pokes[OWNED_SLOTS + shift] = b"".join(word(rng.randrange(1, 5)) for _ in range(25))
        pokes[TIMER + shift] = b"".join(word(rng.randrange(10)) for _ in range(4))
        for address in POINTS:
            pokes[address + shift] = word(rng.randrange(0, 6))
        pokes[TURN_NUMBER + shift] = word(rng.randrange(1, 26))
        if rng.random() < 0.3:                   # the current player past the last: the panel shows the last's emblem
            pokes[CURRENT_PLAYER + shift] = word(state.num_players + 1)
        yield [rng.randrange(0, 200), rng.randrange(0, 60), rng.choice((0, 1))], pokes
