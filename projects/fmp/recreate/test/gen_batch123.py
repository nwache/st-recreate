"""Case generators for batch 123: start_game, the game's record and then the game.

start_game allocates HEX_OVERLAY_BANK's 0x108-byte record (the long 4, the bytes 1 and 0x20, init_settings_record's
tile) and calls game_main, which never returns. A case stops at game_main's entry (its own stop, cases.STOP): the
record is what is compared, on batch 23's scene with the pointer's old value random. Host only (main_menu's cases run
the same path, from the menu's endings).
"""
from recreate_kit.batch.cases import STOP, case
from gen_batch23 import _scene
from world import long

GAME_MAIN_PC = 0x10a6e
HEX_OVERLAY_BANK = 0x2ab56


@case("start_game", count=6, poison=False, max_insns=10_000_000)
def start_game(rng, shift):
    while not shift:
        _, pokes = _scene(rng, shift)
        pokes.update({HEX_OVERLAY_BANK + shift: long(rng.randrange(1 << 32)), STOP: GAME_MAIN_PC + shift})
        yield [], pokes
