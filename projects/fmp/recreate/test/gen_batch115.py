"""Case generators for batch 115: prompt_save_disk and save_game_dialog, the disk swaps.

game_disk_present asks whether the game disk is in by opening toutspr.pak. A case stages that file present or DECLARED
ABSENT (the kit's harness.stage_files(..., absent=...): Fopen answers EFILNF), and the player's swap is a scheduled
store to the file's absent flag at the press that ends the prompt's last round. Each round of the prompt is
prompt_insert_disk's loop body: the banner over a copy of the front screen, a swap, wait_for_press (released, then
pressed: scheduled stores into MOUSE_BUTTONS at poll_select_input's site), a swap. A press that leaves the disk as it
was is a round too, so up to three rounds run before the swap.

save_game_dialog runs that prompt, then batch 113's save dialog (gen_batch112.selector_script, save mode), then
redraw_board over gen_batch38's board scene; the screen swaps tick FRCLOCK through one repeating store.
"""
import harness
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch14 import GAME_FILE_BYTES, SAVE_AREA, SAVE_BUFFER, _noise
from gen_batch23 import BANK, _scene
from gen_batch33 import LOADED_BANK, LOADED_BARGE_BANK, SHOT_BANK, SHOT_SPRITES
from gen_batch38 import SELECT_POLL_PC, _flip, board_scene
from gen_batch112 import (DIR_SPRITES, KEY_PC, LAST_KEY, MOUSE_BUTTONS, MOUSE_X, SAVE_GAMES, SAVED_BACK, SCREEN_BACK,
                          selector_script)
from gen_batch113 import DIALOG_Y, ENDINGS, SAVE_COL8
from world import long, word

GAME_DISK_FILE = "toutspr.pak"                        # as game_disk_present spells it
TIMER_RUNNING = 0x2ae22
OTHERS = ("README", "MUSIQUE.PAK")                    # names the save dialog's *.FUL does not list
MAX_ROUNDS = 3
# board_scene's shot and loaded-barge banks sit where the staged files' bytes start ($C0000), which the save writes:
# moved clear of them (and of _flip's FRONT at $D8000)
MOVED_BANKS = ((SHOT_SPRITES, SHOT_BANK, 0xe0000), (LOADED_BARGE_BANK, LOADED_BANK, 0xe2000))


def disk_prompt(rng, shift, pokes, prompt_while, rounds, files=()):
    """toutspr.pak staged (after `files`) so that the prompt (`prompt_while`: 1 while the game disk is in) runs `rounds`
    rounds, the disk swapped at the last round's press; the presses and the swap as schedule entries, returned"""
    present = prompt_while == 1 if rounds else prompt_while == 0
    staged, handles = harness.stage_files([*files, (GAME_DISK_FILE, _noise(rng, 16))],
                                          absent=() if present else (GAME_DISK_FILE,))
    pokes.update(staged)
    held = rounds and rng.random() < 0.3              # a button still down from the click that opened the prompt
    down = rng.randrange(1, 4)
    pokes.update({MOUSE_BUTTONS + shift: bytes([down if held else 0]), LAST_KEY + shift: b"\0"})
    entries, polls = [], 0
    for _ in range(rounds):
        if held:                                      # polls that see it down, then the one that sees it released
            polls += rng.choice((0, 1, 2)) + 1
            entries.append({"pc": SELECT_POLL_PC + shift, "nth": polls, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0})
        else:
            polls += 1
        polls += rng.choice((0, 1, 3)) + 1            # idle polls, then the press
        down = rng.randrange(1, 4)
        entries.append({"pc": SELECT_POLL_PC + shift, "nth": polls, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": down})
        held = True
    if rounds:
        entries.append({"pc": SELECT_POLL_PC + shift, "nth": polls, "addr": harness.fs_absent_flag(handles[GAME_DISK_FILE]),
                        "width": 4, "value": int(present)})
    return entries


@case("prompt_save_disk", count=24, poison=False, max_insns=40_000_000)
def prompt_save_disk(rng, shift):
    """the save disk already in, or one to three rounds before the swap"""
    while True:
        _, pokes = _scene(rng, shift)
        rounds = rng.choice((0, 1, 1, 2, MAX_ROUNDS))
        entries = disk_prompt(rng, shift, pokes, 1, rounds)
        _flip(rng, shift, pokes, swaps=2 * rounds, schedule=entries)
        yield [], pokes


@case("save_game_dialog", count=24, poison=False, max_insns=200_000_000)
def save_game_dialog(rng, shift):
    """a board on screen, the prompt (zero to three rounds), then the save dialog ending in a save, a cancel or a typed
    name given up; the board redrawn"""
    while True:
        pokes = board_scene(rng, shift)
        for pointer, bank, moved in MOVED_BANKS:
            pokes[moved] = pokes.pop(bank)
            pokes[pointer + shift] = long(moved)
        pokes.update({SCREEN_BACK + shift: long(SAVED_BACK), DIR_SPRITES + shift: long(BANK),
                      MOUSE_X + shift: word(0) + word(0), SAVE_BUFFER + shift: long(SAVE_AREA),
                      SAVE_AREA: _noise(rng, 0x1400), TIMER_RUNNING + shift: word(rng.choice((0, 1)))})
        games = rng.sample(SAVE_GAMES, rng.choice((0, 1, 2, 5, rng.randint(1, 9))))
        files = [(name, b"", GAME_FILE_BYTES + 16) for name in games]
        files += [(name, b"\0" * 16) for name in rng.sample(OTHERS, rng.randint(0, 2))]
        rounds = rng.choice((0, 1, 2, MAX_ROUNDS))
        entries = disk_prompt(rng, shift, pokes, 1, rounds, files)
        if rounds:                                    # the prompt's last press released before the selector's first read
            entries.append({"pc": KEY_PC + shift, "nth": 1, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0})
        dialog = selector_script(rng, shift, SAVE_COL8 * 8, DIALOG_Y, len(games), 1, ENDINGS)
        entries += dialog[SCHEDULE]
        if len(entries) >= 64:                        # the kit's OS_SCHED_MAX, less the FRCLOCK tick
            continue
        _flip(rng, shift, pokes, schedule=entries, ticking=True)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | set(dialog[WAIT_SITES]))
        yield [], pokes
