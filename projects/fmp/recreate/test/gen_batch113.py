"""Case generators for batch 113: save_or_load_dialog and choose_emblem_file, the two dialogs over file_selector.

A case stages a directory -- names the dialog's pattern matches (*.FUL or *.EMB) and a few it does not -- and runs
the selector through batch 112's script (gen_batch112.selector_script), ending in OK with a name picked, cancel, or
in save mode a typed name given up with Esc.
save_or_load_dialog then saves into the picked file (staged with room for a whole game) or loads it (staged with a
game's bytes, or fewer: a short read is no error); choose_emblem_file loads the picked emblem file into the block
EMBLEM_FILE_BUFFER points at, or into a block Malloc'd for it when that is 0.

The save / load failures (WRITE ERROR, READ ERROR) are not reached: the OS model answers no I/O error -- a read or
write it cannot serve refuses the run -- and every name the selector offers is a staged file that opens.
"""
import harness
from recreate_kit.batch.cases import case
from gen_batch12 import _state
from gen_batch14 import GAME_FILE_BYTES, GAME_PARTS, EMBLEM_SPRITES, SAVE_BUFFER, EMBLEM_BANK, SAVE_AREA, _noise
from gen_batch18 import SCREEN
from gen_batch23 import BANK, _scene
from gen_batch112 import (DIR_SPRITES, LAST_KEY, MOUSE_BUTTONS, MOUSE_X, OTHERS, SAVE_GAMES, SAVED_BACK, SCREEN_BACK,
                          SCREEN_FRONT, selector_script)
from world import long, word

SAVE_COL8, EMBLEM_COL8, DIALOG_Y = 5, 0x16, 0x18
EMBLEM_FILE_BUFFER = 0x2bae8
EMBLEM_BLOCK = 0xa4000
EMBLEM_FILE_BYTES = 0x240                             # player_setup_screen's block for one emblem file
EMBLEMS = ("AIGLE.EMB", "LION.EMB", "ROSE.EMB", "TETE.EMB", "X.EMB", "SOLEIL.EMB")
# no typed name: one the model never staged would be refused; a typed name given up (Esc) draws the default name and
# returns 0, in save mode only (choose_emblem_file's mode 0 has no name button)
ENDINGS = ("ok", "ok", "ok", "cancel", "give up")


def _dialog_scene(rng, shift):
    """the scene the selector draws on: the screens, dir.spr's window, the input bytes at rest"""
    _, pokes = _scene(rng, shift)
    pokes.update({SCREEN_FRONT + shift: long(SCREEN), SCREEN_BACK + shift: long(SAVED_BACK),
                  DIR_SPRITES + shift: long(BANK), MOUSE_X + shift: word(0) + word(0),
                  MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
    return pokes


@case("save_or_load_dialog", count=40, poison=False, max_insns=80_000_000)
def save_or_load_dialog(rng, shift):
    while True:
        saving = rng.random() < 0.5
        pokes = {} if saving else _state(rng, shift)  # load_game_file unpacks the state through these pointers
        pokes.update(_dialog_scene(rng, shift))
        pokes.update({address + shift: _noise(rng, size) for address, size in GAME_PARTS.items()})
        pokes.update({EMBLEM_SPRITES + shift: long(EMBLEM_BANK), SAVE_BUFFER + shift: long(SAVE_AREA),
                      EMBLEM_BANK: _noise(rng, 0x820), SAVE_AREA: _noise(rng, 0x1400)})
        games = rng.sample(SAVE_GAMES, rng.choice((0, 1, 2, 4, 5, rng.randint(1, 9))))
        files = []
        for name in games:
            data = b"" if saving else _noise(rng, rng.choice((GAME_FILE_BYTES, rng.randrange(0, GAME_FILE_BYTES))))
            files.append((name, data, GAME_FILE_BYTES + 16))
        files += [(name, b"\0" * 16) for name in rng.sample(OTHERS, rng.randint(0, 2))]
        staged, _ = harness.stage_files(files)
        pokes.update(staged)
        pokes.update(selector_script(rng, shift, SAVE_COL8 * 8, DIALOG_Y, len(games), int(saving), ENDINGS))
        yield [int(saving)], pokes


@case("choose_emblem_file", count=30, poison=False, max_insns=60_000_000)
def choose_emblem_file(rng, shift):
    while True:
        pokes = _dialog_scene(rng, shift)
        emblems = rng.sample(EMBLEMS, rng.choice((0, 1, 2, 4, 5, rng.randint(1, 6))))
        files = [(name, _noise(rng, rng.choice((EMBLEM_FILE_BYTES, rng.randrange(0, EMBLEM_FILE_BYTES)))))
                 for name in emblems]
        files += [(name, b"\0" * 16) for name in rng.sample(SAVE_GAMES[:3] + OTHERS, rng.randint(0, 2))]
        staged, _ = harness.stage_files(files)
        pokes.update(staged)
        block = EMBLEM_BLOCK if rng.random() < 0.8 else 0
        pokes.update({EMBLEM_FILE_BUFFER + shift: long(block), EMBLEM_BLOCK: _noise(rng, EMBLEM_FILE_BYTES)})
        pokes.update(selector_script(rng, shift, EMBLEM_COL8 * 8, DIALOG_Y, len(emblems), 0, ENDINGS))
        yield [], pokes
