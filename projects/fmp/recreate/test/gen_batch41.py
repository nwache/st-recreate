"""Case generators for batch 41: the credits, the set-up screen, the disk prompts (swaps scheduled as in batch 38)."""
from pathlib import Path

import harness
from recreate_kit.batch.cases import case
from gen_batch10 import ENTRIES
from gen_batch11 import EMBLEM_CHOICE_SPRITES, EMBLEM_SPRITES, SETUP_SLOT_USED, _screen_and_bank
from gen_batch12 import _noise
from gen_batch23 import _scene
from gen_batch31 import PAK_SCREEN_BUFFER
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import _flip
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import G, long, word

BIN = Path(__file__).resolve().parents[2] / "bin"
PAK_BUFFER, TEXT = 0xa0000, 0x50000
SETUP_ICONS_FIRST, TIME_LIMIT, TIME_LIMITS = 0x2bae2, 0x2ae28, 10   # the clock hand tables' entries
PLAYER_NAMES = 0x29104


@case("show_credits", count=4, poison=False, max_insns=80_000_000)
def show_credits(rng, shift):
    """credits.pak staged; wait_for_press: nothing down at first, then a press after a few idle polls"""
    while True:
        _, pokes = _scene(rng, shift)
        staged, _ = harness.stage_files([("credits.pak", (BIN / "CREDITS.PAK").read_bytes())])   # as the program spells it
        pokes.update(staged)
        pokes.update({PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER), PAK_BUFFER: _noise(rng, 64),
                      MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
        press = [{"pc": SELECT_POLL_PC + shift, "nth": 1 + rng.choice((1, 1, 2, 4)), "addr": MOUSE_BUTTONS + shift, "width": 1,
                  "value": rng.randrange(1, 4)}]
        _flip(rng, shift, pokes, schedule=press)
        yield [], pokes


@case("draw_setup_screen", count=40, poison=False, max_insns=40_000_000)
def draw_setup_screen(rng, shift):
    """a random slot, button, turn time and framing (all, or the slot's name, used or not)"""
    while True:
        _, pokes = _scene(rng, shift)
        pokes.update(_screen_and_bank(rng, shift, EMBLEM_CHOICE_SPRITES))
        pokes[EMBLEM_SPRITES + shift] = pokes[EMBLEM_CHOICE_SPRITES + shift]
        pokes.update({PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER), PAK_BUFFER: _noise(rng, 32040),
                      SETUP_ICONS_FIRST + shift: word(rng.randrange(0, ENTRIES - 6)),
                      SETUP_SLOT_USED + shift: b"".join(word(rng.choice((0, 1, 0x100))) for _ in range(4)) + word(1),
                      TIME_LIMIT + shift: word(rng.randrange(0, TIME_LIMITS)),
                      G["num_players"] + shift: word(rng.randrange(2, 5)),
                      PLAYER_NAMES + shift: bytes(rng.choice((0, rng.randrange(0x21, 0x7f))) for _ in range(5 * 32))})
        _flip(rng, shift, pokes)
        yield [rng.randrange(0, 4), rng.choice((0, 1, 0x100)), rng.choice((0, 0, 1, 0x100))], pokes


def _game_disk(rng):
    """the game disk in (toutspr.pak staged): the prompts' no-prompt path. The loop body (the disk out, a swap) is
    pinned by batch 115's prompt_save_disk, on the kit's declared-absent files"""
    pokes, _ = harness.stage_files([("toutspr.pak", _noise(rng, 16))])
    return pokes


@case("prompt_insert_disk", count=10, poison=False)
def prompt_insert_disk(rng, shift):
    while True:
        yield [TEXT, 0], _game_disk(rng)


@case("prompt_game_disk", count=5, poison=False)
def prompt_game_disk(rng, shift):
    while True:
        yield [], _game_disk(rng)
