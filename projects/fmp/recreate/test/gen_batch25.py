"""Case generators for batch 25: the message bar text, the blank input field, the selected unit's panel."""
from recreate_kit.batch.cases import case
from gen_batch20 import ACTION_MODE, DIGIT_SPRITES, GAME_SETTING_A, HOLD_COUNTS, ORE_ABOARD, TURRETS_LEFT
from gen_batch23 import _scene
from world import BARGE, CRAB, LAYER, ASTRONEF, TANK, PONTOON, TYPE, UNITS, word

TEXT, SAVED_ACTION_POINTS = 0x50000, 0x2ac08
ORE_SPRITES = 0x2b108                   # _scene's bank pointer: the digits use the same bank


def _text(rng):
    return bytes(rng.randrange(0x20, 0x7f) for _ in range(rng.choice((0, 1, 10, rng.randrange(0, 36))))) + b"\0"


@case("draw_blank_field", count=30, max_insns=2_000_000)
def draw_blank_field(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes[TEXT] = _text(rng)
        yield [rng.randrange(0, 40), rng.randrange(0, 190), rng.randrange(16), rng.randrange(16), TEXT], pokes


@case("show_message_at", count=40, max_insns=4_000_000)
def show_message_at(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes[TEXT] = _text(rng)
        yield [TEXT, rng.randrange(0, 170)], pokes


@case("show_message", count=10, max_insns=4_000_000)
def show_message(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes[TEXT] = _text(rng)
        yield [TEXT], pokes


@case("draw_selected_unit_panel", count=80, max_insns=4_000_000)
def draw_selected_unit_panel(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        kind = rng.choice((CRAB, BARGE, LAYER, ASTRONEF, TANK, PONTOON))
        units = [u for u in range(1, UNITS) if state.records[u][TYPE] == kind] or [1]
        pokes.update({ACTION_MODE + shift: word(rng.choice((0, 1, 1))), GAME_SETTING_A + shift: word(rng.choice((0, 1))),
                      DIGIT_SPRITES + shift: pokes[ORE_SPRITES + shift],
                      SAVED_ACTION_POINTS + shift: b"".join(word(rng.choice((0, 5, 10))) for _ in range(5))})
        for table, top in ((HOLD_COUNTS, 30), (TURRETS_LEFT, 4), (ORE_ABOARD, 25)):
            pokes[table + shift] = b"".join(word(rng.randrange(top)) for _ in range(5))
        yield [rng.randrange(0, 200), rng.randrange(0, 100), rng.choice(units), rng.choice((0, rng.randrange(0, 69)))], pokes
