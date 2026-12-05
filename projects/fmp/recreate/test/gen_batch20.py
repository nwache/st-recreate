"""Case generators for batch 20: the path numbers, the computer players' slots, the zone overlay, the astronef panel."""
from recreate_kit.batch.cases import case
from gen_batch16 import BANK, _panel_case
from gen_batch19 import VIEW_ROW, _screen
from world import ASTRONEF, long, word, world

PATH_COLS, PATH_ROWS = 0x2ae68, 0x2aea4
ACTION_MODE, GAME_SETTING_A = 0x2ae36, 0x2acb2
DIGIT_SPRITES = 0x2b122                 # the tally's digits: the panels' bank too
HOLD_COUNTS, TURRETS_LEFT, ORE_ABOARD = 0x2aaa4, 0x2ab76, 0x2aefa   # words per slot: the tally's terms


@case("draw_path_numbers", count=60, max_insns=2_000_000)
def draw_path_numbers(rng, shift):
    while True:
        pokes = _screen(rng, shift)
        view_row = rng.randrange(0, 15)
        pokes[VIEW_ROW + shift] = word(view_row) + word(rng.randrange(0, 30))
        steps = 40
        pokes[PATH_COLS + shift] = bytes(rng.randrange(0, 37) for _ in range(steps))
        pokes[PATH_ROWS + shift] = bytes(rng.choice((view_row, rng.randrange(0, 24))) for _ in range(steps))
        yield [rng.choice((rng.randrange(0, 20), 0, -1, rng.randrange(20, 39)))], pokes


@case("draw_computer_player_slots", count=40)
def draw_computer_player_slots(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update(_screen(rng, shift))
        yield [], pokes


@case("draw_zone_overlay", count=40, max_insns=4_000_000)
def draw_zone_overlay(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update(_screen(rng, shift))
        yield [rng.randrange(0, 29), rng.randrange(0, 15)], pokes


@case("draw_astronef_panel", count=80, max_insns=4_000_000)
def draw_astronef_panel(rng, shift):
    while True:
        args, pokes = _panel_case(rng, shift, (ASTRONEF,))
        pokes.update({ACTION_MODE + shift: word(rng.choice((0, 1, 1, 2))), GAME_SETTING_A + shift: word(rng.choice((0, 0, 1))),
                      DIGIT_SPRITES + shift: long(BANK)})
        for table, top in ((HOLD_COUNTS, 30), (TURRETS_LEFT, 4), (ORE_ABOARD, 25)):     # a tally the game can show
            pokes[table + shift] = b"".join(word(rng.randrange(top)) for _ in range(5))
        yield args + [rng.choice((0, rng.randrange(0, 69)))], pokes
