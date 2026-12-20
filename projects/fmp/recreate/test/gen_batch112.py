"""Case generators for batch 112: file_selector, the disk dialogs' file selector.

A case stages a few files (most named like saved games, *.FUL) and runs the selector over a script of rounds
(input_script.selector_script, which the emblem editor's load and save share).
"""
from recreate_kit.batch.cases import case
import harness
from gen_batch23 import BANK, _scene
from gen_batch18 import SCREEN
from input_script import KEY_PC, LAST_KEY, MOUSE_BUTTONS, MOUSE_X, selector_script  # noqa: F401  (re-exported)
from world import long, word

SCREEN_FRONT, SCREEN_BACK, DIR_SPRITES = 0x2ab48, 0x2ab70, 0x2ad4a
SAVED_BACK = 0x7c000                                  # the back screen's pointer, only saved and put back
PATTERN, NAMES, EXTENSION, DEFAULT_NAME = 0xa0000, 0xa1000, 0xa0100, 0xa0200
NAMES_BYTES = 3000 + 13
SAVE_GAMES = ("GAME1.FUL", "PARTIE.FUL", "FMP.FUL", "A.FUL", "TOTO.FUL", "LUNDI.FUL", "B2.FUL", "XX.FUL", "SAVE9.FUL")
OTHERS = ("TOUTSPR.PAK", "README", "MUSIQUE.PAK")


@case("file_selector", count=60, poison=False, max_insns=60_000_000)
def file_selector(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        names = rng.sample(SAVE_GAMES, rng.choice((0, 1, 3, 4, 4, 5, 8, rng.randint(0, 9)))) + rng.sample(OTHERS, rng.randint(0, 2))
        staged, _ = harness.stage_files([(name, b"\0" * 16) for name in names])
        pokes.update(staged)
        count = sum(name.endswith(".FUL") for name in names)
        col8, y = rng.randrange(0, 26), rng.randrange(0, 140)
        x0 = col8 * 8
        mode = rng.choice((0, 1, 1, 2))
        default_name = rng.choice((0, DEFAULT_NAME))
        pokes.update({PATTERN: b"*.FUL\0", EXTENSION: b"FUL\0", DEFAULT_NAME: b"NOM\0", NAMES: bytes(NAMES_BYTES),
                      SCREEN_FRONT + shift: long(SCREEN), SCREEN_BACK + shift: long(SAVED_BACK),
                      DIR_SPRITES + shift: long(BANK), MOUSE_X + shift: word(0) + word(0),
                      MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
        pokes.update(selector_script(rng, shift, x0, y, count, mode))
        yield [col8, y, NAMES, mode, EXTENSION, default_name, rng.choice((0, 0x10)), PATTERN], pokes
