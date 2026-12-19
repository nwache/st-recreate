"""Case generators for batch 117: main_menu, to the game it starts.

main_menu never returns: a case is a script of menu rounds that ends in a choice reaching start_game, which makes its
record and stops at game_main's entry, the case's own stop (batch 123; until then a cut, src/cut.c). Each pass of the menu
reads LAST_KEY (F1-F6, keypad 1-6) and otherwise polls poll_select_input, so every input is a scheduled store at
that poll's site, after a few idle polls: a key, a left click on a button (or off every button, or a right click,
both ignored), or Return / Enter with the pointer on a button. A Python model counts the arrivals at each wait site
the rounds reach, so each store lands where the original reads it:
- the credits (2): credits.pak, the key or button released at show_credits' swap, wait_for_press (one poll sees
  nothing down, then a press), the press released at draw_main_menu's swap;
- the emblem editor (3): the kit's declared Pexec (batch 116), the input released at draw_main_menu's swap;
- the keyboard layout (5): the input released at wait_input_released's two reads (input_released_polled);
- the endings: a new game (1) or a saved game (4), both through start_game; and in every INTRO_EVERY-th case the
  intro first (0) on batch 99's setup (its files, the sound state, its screens), the choice's input released at the
  intro's first swap and its loop ended by a press some frames in.
The swaps tick FRCLOCK through one repeating store; the game disk is in (toutspr.pak staged), so prompt_game_disk
never prompts.
"""
from pathlib import Path

import harness
from recreate_kit import os_map
from recreate_kit.batch.cases import DECLARED_CALL, SCHEDULE, STOP, WAIT_SITES, case
from gen_batch12 import _noise
from gen_batch23 import _scene
from gen_batch38 import SCREEN_FRONT, SELECT_POLL_PC, SWAP_VBL_WAIT_PC, _flip
from gen_batch60 import _state as _sound
from gen_batch88 import AZERTY_PROBE
from gen_batch99 import (BACK, BUFFER, FILES as INTRO_FILES, FRONT, MUSIC_STEPS, MUSIC_STEPS_BYTES, PAK_SCREEN_BUFFER,
                         PRESS_FRAMES, SAMPLE_PLAYING, SAMPLE_WAIT, SCREEN_BACK, SCREEN_BYTES, SCREEN_FRONT, TITLE_FRAMES,
                         UNLOAD_WAIT)
from gen_batch105 import KEYBOARD_REMAP, TRAP6_SLOT
from gen_batch116 import EXIT_CODES, GEMDOS, PEXEC, PEXEC_WORDS
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import long, word

BIN = Path(__file__).resolve().parents[2] / "bin"
CURSOR_VISIBLE, CURSOR_DRAWN_SCREEN = 0x2a276, 0x2a272
MOUSE_X = 0x2a1ac                                     # then MOUSE_Y: one long store moves the pointer
INPUT_BUTTONS_WAIT_PC, INPUT_KEY_WAIT_PC = 0x1954a, 0x19550
GAME_MAIN_PC = 0x10a6e
INTRO_CHOSEN, LOADING_SAVED_GAME = 0x2ab54, 0x295f2
PAK_BUFFER = 0xa0000
MENU_FILES = (("icone.PAK", "ICONE.PAK"), ("ecran1.pak", "ECRAN1.PAK"))   # as the program opens them, and the disk's name
CREDITS_FILE = ("credits.pak", "CREDITS.PAK")
GAME_DISK_FILE = "toutspr.pak"
INTRO, NEW_GAME, CREDITS, EMBLEMS, LOAD_GAME, LAYOUT = range(6)
F1, KEYPAD = 0x3b, (0x6d, 0x6e, 0x6f, 0x6a, 0x6b, 0x6c)   # keypad 1-6 by choice
RETURN, ENTER = 0x1c, 0x72
LEFT, RIGHT = 2, 1
# main_menu_buttons ($28EAE): each button's x0, x1, y0, y1 (find_rect_at's table, ids 0-5)
BUTTONS = tuple((0x18 + 0x30 * n, 0x38 + 0x30 * n, 0xa3, 0xc1) for n in range(6))
MISSES = ((5, 5), (0x40, 0xb0), (0x100, 0x20), (0x18, 0xc2))   # off every button
IGNORED_KEYS = (0x3a, 0x41, 0x69, 0x70, 0x39)         # F1-F6's and the keypad rows' neighbours, space: no choice
METHODS = ("f-key", "keypad", "click", "return", "f-key", "keypad", "click")   # swept in turn, from a per-case offset
INTRO_EVERY = 8


class Menu:
    """the script being built: the stores, and the arrivals so far at each wait site"""

    def __init__(self, rng, shift, offset=0):
        self.rng, self.shift, self.entries, self.method = rng, shift, [], offset
        self.arrivals = {SELECT_POLL_PC: 0, SWAP_VBL_WAIT_PC: 1, INPUT_BUTTONS_WAIT_PC: 0, INPUT_KEY_WAIT_PC: 0}  # draw_main_menu swapped
        self.key_down = self.button_down = False

    def store(self, pc, addr, width, value, nth=None):
        self.entries.append({"pc": pc + self.shift, "nth": nth or self.arrivals[pc], "addr": addr + self.shift, "width": width,
                             "value": value})

    def next_poll(self, idle=None):
        self.arrivals[SELECT_POLL_PC] += 1 + (self.rng.choice((0, 0, 1, 3)) if idle is None else idle)

    def ignored(self, key=None):
        """a click off every button, a right click, or a key that is no choice (`key`, else maybe one at random): polled
        and dropped; it stays down"""
        self.next_poll()
        kind = "key" if key is not None else self.rng.choice(("miss", "right", "key"))
        if kind == "key":
            self.store(SELECT_POLL_PC, LAST_KEY, 1, self.rng.choice(IGNORED_KEYS) if key is None else key)
            self.key_down = True
            return
        if kind == "miss":
            self.store(SELECT_POLL_PC, MOUSE_X, 4, _point(*self.rng.choice(MISSES)))
        self.store(SELECT_POLL_PC, MOUSE_BUTTONS, 1, LEFT if kind == "miss" else RIGHT)
        self.button_down = True

    def choose(self, choice):
        """the round's input at the next poll: a key (F-key or keypad), a left click on the button, or Return / Enter"""
        self.next_poll()
        how = METHODS[self.method % len(METHODS)]
        self.method += 1
        if how in ("f-key", "keypad"):
            self.store(SELECT_POLL_PC, MOUSE_BUTTONS, 1, 0)
            self.store(SELECT_POLL_PC, LAST_KEY, 1, F1 + choice if how == "f-key" else KEYPAD[choice])
            self.key_down, self.button_down = True, False
            return
        self.store(SELECT_POLL_PC, MOUSE_X, 4, _point(*_on_button(self.rng, choice)))
        if how == "click":
            self.store(SELECT_POLL_PC, MOUSE_BUTTONS, 1, LEFT)
            self.button_down = True                   # a key held from an ignored round stays down
        else:
            self.store(SELECT_POLL_PC, MOUSE_BUTTONS, 1, 0)
            self.store(SELECT_POLL_PC, LAST_KEY, 1, self.rng.choice((RETURN, ENTER)))
            self.key_down, self.button_down = True, False

    def release_at_swap(self):
        """the next swap: everything released there"""
        self.arrivals[SWAP_VBL_WAIT_PC] += 1
        self.store(SWAP_VBL_WAIT_PC, LAST_KEY, 1, 0)
        self.store(SWAP_VBL_WAIT_PC, MOUSE_BUTTONS, 1, 0)
        self.key_down = self.button_down = False

    def credits(self):
        self.release_at_swap()                        # show_credits' swap
        self.next_poll(idle=0)                        # wait_for_press: nothing down...
        self.next_poll()                              # ... then a right press
        self.store(SELECT_POLL_PC, MOUSE_BUTTONS, 1, RIGHT)
        self.release_at_swap()                        # draw_main_menu's

    def layout(self):
        """input_released_polled: the buttons' read until 0, then the key's (released at its first read)"""
        if self.button_down:
            self.arrivals[INPUT_BUTTONS_WAIT_PC] += 1 + self.rng.choice((0, 1, 2))
            self.store(INPUT_BUTTONS_WAIT_PC, MOUSE_BUTTONS, 1, 0)
        else:
            self.arrivals[INPUT_BUTTONS_WAIT_PC] += 1
        self.arrivals[INPUT_KEY_WAIT_PC] += 1
        if self.key_down:
            self.store(INPUT_KEY_WAIT_PC, LAST_KEY, 1, 0)
        self.key_down = self.button_down = False


def _point(x, y):
    return (x & 0xffff) << 16 | (y & 0xffff)


def _on_button(rng, choice):
    x0, x1, y0, y1 = BUTTONS[choice]
    return rng.choice((x0, x1, rng.randint(x0, x1))), rng.choice((y0, y1, rng.randint(y0, y1)))


def _files(names):
    return [(name, (BIN / disk).read_bytes()) for name, disk in names] + [(GAME_DISK_FILE, b"\0" * 16)]


def _keyboard(rng):
    table = bytearray(_noise(rng, os_map.OS_KEYTBL_TABLE_BYTES))
    table[AZERTY_PROBE] = ord(rng.choice("aaq"))
    return {os_map.OS_KEYTBL_TABLES: bytes(table), os_map.OS_KEYTAB: bytes(12)}


def _common(rng, shift, pokes):
    pokes.update(_keyboard(rng))
    pokes.update({KEYBOARD_REMAP + shift: bytes([rng.randrange(256)]), TRAP6_SLOT: long(rng.randrange(1 << 32)),
                  LAST_KEY + shift: b"\0", MOUSE_BUTTONS + shift: b"\0", MOUSE_X + shift: long(0),
                  INTRO_CHOSEN + shift: word(rng.randrange(1 << 16)), LOADING_SAVED_GAME + shift: word(rng.randrange(1 << 16))})


def _cursor(rng, shift, pokes):
    """the pointer as the VBL leaves it before the menu: shown and drawn on the front screen (half the cases), or hidden"""
    shown = rng.random() < 0.5
    pokes[CURSOR_VISIBLE + shift] = b"\xff" if shown else b"\0"
    pokes[CURSOR_DRAWN_SCREEN + shift] = pokes[SCREEN_FRONT + shift] if shown else long(0)


def _menu_case(rng, shift, n):
    """a few rounds (credits, the emblem editor, the layout, ignored inputs), then a new game or a saved game"""
    _, pokes = _scene(rng, shift)
    menu = Menu(rng, shift, offset=n)
    rounds = [rng.choice((CREDITS, EMBLEMS, LAYOUT, LAYOUT, "ignored")) for _ in range(rng.choice((0, 1, 2, 3, 4)))]
    if n % 3 == 0:                                    # every third case first holds a key that is no choice, in turn
        menu.ignored(IGNORED_KEYS[(n // 3) % len(IGNORED_KEYS)])
    for choice in rounds:
        if choice == "ignored":
            menu.ignored()
            continue
        menu.choose(choice)
        {CREDITS: menu.credits, EMBLEMS: menu.release_at_swap, LAYOUT: menu.layout}[choice]()
    menu.choose(rng.choice((NEW_GAME, LOAD_GAME)))
    staged, _ = harness.stage_files(_files(MENU_FILES + ((CREDITS_FILE,) if CREDITS in rounds else ())))
    pokes.update(staged)
    pokes[PAK_SCREEN_BUFFER + shift] = long(PAK_BUFFER)
    if EMBLEMS in rounds:
        pokes[DECLARED_CALL] = {"trap": GEMDOS, "function": PEXEC, "words": PEXEC_WORDS, "result": rng.choice(EXIT_CODES)}
    _common(rng, shift, pokes)
    _flip(rng, shift, pokes, ticking=True, schedule=menu.entries)
    _cursor(rng, shift, pokes)
    return pokes, menu


def _intro_case(rng, shift, frames, method):
    """choice 0 first (by METHODS[`method`]): the intro on batch 99's setup, its loop ended `frames` frames in, then
    start_game"""
    staged, _ = harness.stage_files(_files(MENU_FILES) + [(name, (BIN / name.upper()).read_bytes()) for name in INTRO_FILES])
    pokes = dict(staged)
    pokes.update(_sound(rng, shift))
    menu = Menu(rng, shift, offset=method)
    menu.choose(INTRO)
    menu.release_at_swap()                            # the intro's first swap: the choice's input released
    menu.store(SWAP_VBL_WAIT_PC, rng.choice((LAST_KEY, MOUSE_BUTTONS)), 1, rng.choice((1, 2, 0x39)),
               nth=menu.arrivals[SWAP_VBL_WAIT_PC] + TITLE_FRAMES + frames)
    menu.store(SAMPLE_WAIT, SAMPLE_PLAYING, 2, 0, nth=rng.randint(1, 4))
    menu.store(UNLOAD_WAIT, SAMPLE_PLAYING, 2, 0, nth=rng.randint(1, 4))
    _common(rng, shift, pokes)
    _flip(rng, shift, pokes, ticking=True, schedule=menu.entries)
    pokes.update({PAK_SCREEN_BUFFER + shift: long(BUFFER), BUFFER: _noise(rng, SCREEN_BYTES), SCREEN_BACK + shift: long(BACK),
                  BACK: _noise(rng, SCREEN_BYTES), SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, SCREEN_BYTES),
                  MUSIC_STEPS + shift: b"\xa5" * MUSIC_STEPS_BYTES})
    _cursor(rng, shift, pokes)
    pokes.pop(0xd8000, None)                          # _flip's own front screen: inside the staged files here
    return pokes, menu


@case("main_menu", count=32, poison=False, max_insns=2_000_000_000)
def main_menu(rng, shift):
    for n in range(1 << 30):
        if n % INTRO_EVERY == INTRO_EVERY - 1:
            if shift:                                 # batch 99's layout is fixed to the unshifted image
                continue
            pokes, menu = _intro_case(rng, shift, PRESS_FRAMES[(n // INTRO_EVERY) % len(PRESS_FRAMES)], n // INTRO_EVERY)
        else:
            pokes, menu = _menu_case(rng, shift, n)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {pc + shift for pc in menu.arrivals}
                                   | ({SAMPLE_WAIT + shift, UNLOAD_WAIT + shift} if n % INTRO_EVERY == INTRO_EVERY - 1 else set()))
        assert len(pokes[SCHEDULE]) <= 64
        pokes[STOP] = GAME_MAIN_PC + shift            # the game it starts: start_game's record made, then stopped
        yield [], pokes
