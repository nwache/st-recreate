"""Case generators for batch 22: the first gprintf callers."""
from recreate_kit.batch.cases import case
from gen_batch16 import BANK, _bank
from gen_batch19 import _screen
from world import long, word, world

NAME = 0x50000
PANEL_FRAME_SPRITES, ASTRONEF_CHOSEN, TIDE_SCHEDULE = 0x2b118, 0x2ae18, 0x2abda


@case("draw_file_title", count=40, max_insns=2_000_000)
def draw_file_title(rng, shift):
    while True:
        pokes = _screen(rng, shift)
        pokes[NAME] = bytes(rng.randrange(0x21, 0x7f) for _ in range(rng.choice((0, 1, 8, rng.randrange(0, 20))))) + b"\0"
        yield [NAME], pokes


@case("draw_owned_astronef_slots", count=40, max_insns=2_000_000)
def draw_owned_astronef_slots(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update(_screen(rng, shift))
        pokes.update({BANK: _bank(rng), PANEL_FRAME_SPRITES + shift: long(BANK),
                      ASTRONEF_CHOSEN + shift: b"".join(word(rng.choice((0, 1, 1, 2))) for _ in range(5))})
        yield [], pokes


@case("draw_tide_forecast", count=60, max_insns=2_000_000)
def draw_tide_forecast(rng, shift):
    while True:
        pokes = _screen(rng, shift)
        pokes[TIDE_SCHEDULE + shift] = bytes(rng.choice((0, 1, 2, 3)) for _ in range(26))   # turns 0..25
        yield [rng.randrange(0, 5), rng.choice((rng.randrange(1, 26), 22, 23, 24, 25, 26))], pokes
