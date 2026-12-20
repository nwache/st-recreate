"""Case generators for the editor's fourth batch: the screen copies, the disk prompts, quit_confirmed.

The editor's prompt_insert_disk (not FULL.PRG's: STATUS.md, step 1) shows its message on the screen it shows and waits
inline: until no button and no key (a key read only when no button is down), then until a button or a key. Each read is
a wait site (include/emblem.h's PROMPT_*_PC); a case's presses, releases and the disk swap are scheduled stores at the
arrivals a plan of rounds gives (_rounds, which follows the four reads as the original makes them). game_disk_present
opens toutspr.pak: staged present, or declared absent and made present by the swap (gen_batch115's method)."""
import harness
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from world import long, word
from gen_emblem1 import SCREEN_BYTES

EDITOR_SCREEN, SPARE_SCREEN, SCREEN_FRONT, SCREEN_BACK = 0x15716, 0x1571a, 0x15734, 0x15738
CADRE_DATA, CURSOR_VISIBLE, MOUSE_BUTTONS, LAST_KEY = 0x15710, 0x14f4c, 0x14e72, 0x14e6e
CLIP = 0x153b6
SHOWN, SPARE, CADRE = 0xa0000, 0xa8000, 0xb0000     # scratch: the two screens, a three-sprite message bar bank
TEXT = 0xb2000
RELEASE_BUTTONS, RELEASE_KEY, PRESS_BUTTONS, PRESS_KEY = 0x1139c, 0x113a2, 0x113aa, 0x113b0
GAME_DISK_FILE = "toutspr.pak"                      # as game_disk_present spells it
MAX_ROUNDS = 3
BAR_SPRITES, BAR_HEIGHT = 3, 16                     # draw_message_bar's left, right and middle pieces: 16 x 16 each


def _noise(rng, length):
    return rng.randbytes(length)


def _bar_bank(rng):
    """a container of three 16 x 16 sprites (one group wide), its long offsets first"""
    sprite = 2 + 8 * BAR_HEIGHT
    offsets = b"".join(long(4 * BAR_SPRITES + n * sprite) for n in range(BAR_SPRITES))
    return offsets + b"".join(bytes((1, BAR_HEIGHT)) + _noise(rng, sprite - 2) for _ in range(BAR_SPRITES))


def _screens(rng, shift):
    """the editor's two screens (screen_back the shown one, as editor_loop sets it), noise, and the bar's bank"""
    return {EDITOR_SCREEN + shift: long(SHOWN), SPARE_SCREEN + shift: long(SPARE), SCREEN_FRONT + shift: long(SHOWN),
            SCREEN_BACK + shift: long(SHOWN), CADRE_DATA + shift: long(CADRE + 4 * 0), CADRE: _bar_bank(rng),
            CURSOR_VISIBLE + shift: b"\0", CLIP + shift: word(0) + word(199) + word(0) + word(319),
            SHOWN: _noise(rng, SCREEN_BYTES), SPARE: _noise(rng, SCREEN_BYTES)}


def _rounds(rng, shift, rounds, swap_flag):
    """the schedule of `rounds` rounds: each a release (the last press held for a few reads, a button or a key) and a
    press after a few idle rounds of reads; the disk swapped at the last press. Arrivals counted per site, following
    the original's reads: a release round reads the buttons, then the key only when no button is down; a press round
    reads the buttons, then the key only when no button is down"""
    arrivals = {RELEASE_BUTTONS: 0, RELEASE_KEY: 0, PRESS_BUTTONS: 0, PRESS_KEY: 0}
    entries, held = [], None                                  # held: (MOUSE_BUTTONS or LAST_KEY, value) down
    if rng.random() < 0.3:                                    # still down from the click that opened the prompt
        held = rng.choice(((MOUSE_BUTTONS, rng.randrange(1, 4)), (LAST_KEY, rng.randrange(1, 0x80))))
    initial = {MOUSE_BUTTONS: 0, LAST_KEY: 0}
    if held:
        initial[held[0]] = held[1]

    def store(site, address, value, width=1):
        entries.append({"pc": site + shift, "nth": arrivals[site], "addr": address, "width": width, "value": value})

    for number in range(rounds):
        # the release: while a button (read at RELEASE_BUTTONS) or a key (RELEASE_KEY, read only when no button) is down
        if held:
            for _ in range(rng.choice((0, 1, 2))):            # reads that still see it down
                arrivals[RELEASE_BUTTONS] += 1
                if held[0] == LAST_KEY:
                    arrivals[RELEASE_KEY] += 1
            site = RELEASE_BUTTONS if held[0] == MOUSE_BUTTONS else RELEASE_KEY
            arrivals[RELEASE_BUTTONS] += 1
            if held[0] == LAST_KEY:
                arrivals[RELEASE_KEY] += 1
            store(site, held[0] + shift, 0)                   # let go before that read
            if held[0] == MOUSE_BUTTONS:
                arrivals[RELEASE_KEY] += 1                    # ...then the key, nothing down: out
        else:
            arrivals[RELEASE_BUTTONS] += 1
            arrivals[RELEASE_KEY] += 1
        # the press: idle reads of both, then a button (at PRESS_BUTTONS) or a key (PRESS_KEY)
        for _ in range(rng.choice((0, 1, 3))):
            arrivals[PRESS_BUTTONS] += 1
            arrivals[PRESS_KEY] += 1
        held = rng.choice(((MOUSE_BUTTONS, rng.randrange(1, 4)), (LAST_KEY, rng.randrange(1, 0x80))))
        arrivals[PRESS_BUTTONS] += 1
        if held[0] == MOUSE_BUTTONS:
            store(PRESS_BUTTONS, MOUSE_BUTTONS + shift, held[1])
            site = PRESS_BUTTONS
        else:
            arrivals[PRESS_KEY] += 1
            store(PRESS_KEY, LAST_KEY + shift, held[1])
            site = PRESS_KEY
        if number == rounds - 1:                              # the disk swapped with the last press
            entries.append({"pc": site + shift, "nth": arrivals[site], "addr": swap_flag[0], "width": 4,
                            "value": swap_flag[1]})
    return entries, {address + shift: bytes((value,)) for address, value in initial.items()}


def disk_prompt(rng, shift, prompt_while, rounds, files=()):
    """the prompt run `rounds` rounds (prompt_while: 1 while the game disk is in), toutspr.pak staged to match;
    `files` staged after it (save_emblem's)"""
    present = prompt_while == 1 if rounds else prompt_while == 0
    staged, handles = harness.stage_files([(GAME_DISK_FILE, _noise(rng, 16))] + list(files),
                                          absent=() if present else (GAME_DISK_FILE,))
    entries, held = _rounds(rng, shift, rounds, (harness.fs_absent_flag(handles[GAME_DISK_FILE]), int(present)))
    pokes = {**_screens(rng, shift), **staged, **held, SCHEDULE: entries,
             WAIT_SITES: sorted(site + shift for site in (RELEASE_BUTTONS, RELEASE_KEY, PRESS_BUTTONS, PRESS_KEY))}
    return pokes


@case("save_editor_screen", count=10)
def save_editor_screen(rng, shift):
    while True:
        yield [], _screens(rng, shift)


@case("restore_editor_screen", count=10)
def restore_editor_screen(rng, shift):
    while True:
        yield [], _screens(rng, shift)


@case("prompt_insert_disk", count=40, poison=False, max_insns=40_000_000)
def prompt_insert_disk(rng, shift):
    while True:
        prompt_while = rng.choice((0, 1))
        pokes = disk_prompt(rng, shift, prompt_while, rng.choice((0, 1, 1, 2, MAX_ROUNDS)))
        text = bytes(rng.randrange(0x20, 0x5b) for _ in range(rng.randrange(1, 30))) + b"\0"
        pokes[TEXT] = text
        yield [TEXT, prompt_while], pokes


@case("prompt_game_disk", count=20, poison=False, max_insns=40_000_000)
def prompt_game_disk(rng, shift):
    while True:
        yield [], disk_prompt(rng, shift, 0, rng.choice((0, 1, 2)))


@case("prompt_save_disk", count=20, poison=False, max_insns=40_000_000)
def prompt_save_disk(rng, shift):
    while True:
        yield [], disk_prompt(rng, shift, 1, rng.choice((0, 1, 2)))


@case("quit_confirmed", count=3)
def quit_confirmed(rng, shift):
    while True:
        yield [], {}
