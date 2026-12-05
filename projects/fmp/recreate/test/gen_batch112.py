"""Case generators for batch 112: file_selector, the disk dialogs' file selector.

A case stages a few files (most named like saved games, *.FUL) and runs the selector over a script of rounds, each
round one pass of its loop: a key (F1-F4 a row, keypad + / - a page, F10 the list again, another key nothing) or a
left click at a point (on a row, a page button, cancel, the name button, or nowhere). The IKBD interrupt writes
LAST_KEY, MOUSE_BUTTONS and the pointer while the selector spins, so each round's input is a scheduled store
(cases.SCHEDULE) at the round's read of LAST_KEY (the pointer is read after it), and a click's release a store at the
release wait. A Python model of the selector's rows / page / pick says which rounds pick a name, so the script ends
in a round that returns: OK (Return, Enter, or the name button outside save mode) with a name picked, cancel
(Backspace or its button), or in save mode the name button and a typed name (input_text_field's keys, then Return
or Esc).
"""
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
import harness
from gen_batch23 import BANK, _scene
from gen_batch18 import SCREEN
from gen_batch37 import ESC_UP_WAIT_PC, FIELD_KEYS, KEY_DOWN_WAIT_PC, KEY_UP_WAIT_PC, Schedule
from world import long, word

MOUSE_X, MOUSE_BUTTONS, LAST_KEY = 0x2a1ac, 0x2a19c, 0x2a198
SCREEN_FRONT, SCREEN_BACK, DIR_SPRITES = 0x2ab48, 0x2ab70, 0x2ad4a
SAVED_BACK = 0x7c000                                  # the back screen's pointer, only saved and put back
KEY_PC, CLICK_PC, RELEASE_PC, TYPE_RELEASE_PC = 0x1e650, 0x1e750, 0x1e986, 0x1e8fc
PATTERN, NAMES, EXTENSION, DEFAULT_NAME = 0xa0000, 0xa1000, 0xa0100, 0xa0200
NAMES_BYTES = 3000 + 13
CLICK = 2
F1, F5, F10, KP_MINUS, KP_PLUS, BACKSPACE, RETURN, ENTER, ESC = 0x3b, 0x3f, 0x44, 0x4a, 0x4e, 0x0e, 0x1c, 0x72, 0x01
OTHER_KEYS = (0, 0, 0x39, 0x10, 0x48)                 # no key, space, 'a', up: no button
# the window's buttons, as the template at $29DCC places them from its corner: (id, x0, x1, y0, y1)
RECTS = ((0, 16, 80, 6, 13), (1, 16, 80, 14, 21), (2, 16, 80, 22, 29), (3, 16, 80, 29, 37), (8, 80, 97, 9, 17),
         (9, 80, 97, 29, 37), (10, 80, 97, 38, 49), (11, 16, 80, 43, 51))
CANCEL, TYPE_NAME = 10, 11
SAVE_GAMES = ("GAME1.FUL", "PARTIE.FUL", "FMP.FUL", "A.FUL", "TOTO.FUL", "LUNDI.FUL", "B2.FUL", "XX.FUL", "SAVE9.FUL")
OTHERS = ("TOUTSPR.PAK", "README", "MUSIQUE.PAK")


class Selector:
    """The selector's model: the rows' page, the count and the pick, as file_selector updates them."""

    def __init__(self, count):
        self.count, self.first, self.chosen = count, 0, -1

    def press(self, button):
        if 0 <= button <= 3:
            self.chosen = button + self.first if self.first + button < self.count else -1
        elif button == 8 and self.first > 0:
            self.first -= 4
        elif button == 9 and self.first < self.count:
            self.first += 4


def _hit(x0, y0, point):
    """the id find_rect_at gives for `point` (the first rectangle holding it), or -1"""
    for rect in RECTS:
        if x0 + rect[1] <= point[0] <= x0 + rect[2] and y0 + rect[3] <= point[1] <= y0 + rect[4]:
            return rect[0]
    return -1


def _point_on(rng, x0, y0, button):
    """a point find_rect_at gives `button` for (the rectangles share edges: the first in the table wins)"""
    rect = next(r for r in RECTS if r[0] == button)
    while True:
        point = x0 + rng.randint(rect[1], rect[2]), y0 + rng.randint(rect[3], rect[4])
        if _hit(x0, y0, point) == button:
            return point


class Script:
    """the rounds' scheduled stores: a round is one arrival at each of KEY_PC, CLICK_PC and (if it does not return)
    RELEASE_PC, so round n's stores are at their sites' nth arrivals"""

    def __init__(self, shift):
        self.shift, self.schedule, self.rounds, self.key, self.buttons = shift, Schedule(), 0, 0, 0

    def _store(self, pc, addr, value, width=1):
        self.schedule.entries.append({"pc": pc + self.shift, "nth": self.rounds, "addr": addr + self.shift,
                                      "width": width, "value": value})

    def round(self, key=0, point=None):
        self.rounds += 1
        if key != self.key:
            self._store(KEY_PC, LAST_KEY, key)
            self.key = key
        buttons = CLICK if point else 0
        if buttons != self.buttons:
            self._store(KEY_PC, MOUSE_BUTTONS, buttons)
            self.buttons = buttons
        if point:
            self._store(KEY_PC, MOUSE_X, (point[0] & 0xffff) << 16 | (point[1] & 0xffff), width=4)

    def released(self):
        """a round that does not return: its click let go at the release wait's first poll"""
        if self.buttons:
            self._store(RELEASE_PC, MOUSE_BUTTONS, 0)
            self.buttons = 0


def _press(rng, script, model, x0, y0, button=None):
    """one round that does not return: a key or a click for `button` (or anything harmless), the model updated"""
    if button is None:
        button = rng.choice((0, 1, 2, 3, 0, 1, 8, 9, 9, 9, -1, -2, 4))   # page down often: past the last page too
    if button == -2:                                   # F10: the list read again, the page back to the first
        script.round(key=F10)
        model.first = 0
    elif rng.random() < 0.5 and button != 4:
        key = {8: KP_PLUS, 9: KP_MINUS, -1: rng.choice(OTHER_KEYS)}.get(button, F1 + button if 0 <= button <= 3 else 0)
        script.round(key=key)
        model.press(button)
    else:
        point = (x0 + rng.randrange(100, 300), y0 + rng.randrange(60, 120)) if button in (-1, 4) else \
            _point_on(rng, x0, y0, button)
        script.round(key=0, point=point)
        model.press(_hit(x0, y0, point))
    script.released()


def _type_name(rng, script, x0, y0, give_up=False):
    """the name button's round in save mode (F5 or a click), then input_text_field's keys and Return or Esc (Esc
    always when `give_up`: no name comes back)"""
    if rng.random() < 0.5:
        script.round(key=F5)
    else:
        script.round(key=0, point=_point_on(rng, x0, y0, TYPE_NAME))
    # the release wait before the field: the button let go, LAST_KEY cleared, at its first poll
    script.schedule.entries.append({"pc": TYPE_RELEASE_PC + script.shift, "nth": 1, "addr": MOUSE_BUTTONS + script.shift,
                                    "width": 1, "value": 0})
    script.schedule.entries.append({"pc": TYPE_RELEASE_PC + script.shift, "nth": 1, "addr": LAST_KEY + script.shift,
                                    "width": 1, "value": 0})
    field = Schedule()
    for key in [rng.choice(FIELD_KEYS) for _ in range(rng.randrange(0, 3))]:
        field.store(KEY_DOWN_WAIT_PC + script.shift, LAST_KEY + script.shift, key)
        field.store(KEY_UP_WAIT_PC + script.shift, LAST_KEY + script.shift, 0)
    last = ESC if give_up else rng.choice((RETURN, RETURN, ESC))
    field.store(KEY_DOWN_WAIT_PC + script.shift, LAST_KEY + script.shift, last)
    if last == ESC:
        field.store(ESC_UP_WAIT_PC + script.shift, LAST_KEY + script.shift, 0)
    script.schedule.entries += field.entries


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


def selector_script(rng, shift, x0, y, count, mode, endings=("ok", "ok", "cancel", "type")):
    """the pokes (SCHEDULE, WAIT_SITES) of a run of the selector at window corner (x0, y) over `count` listed files:
    a few rounds, then one that returns -- OK with a name picked, cancel, or (save mode) a typed name, or one given up
    with Esc ("give up"); batch 113's dialogs reuse it"""
    script, model = Script(shift), Selector(count)
    if rng.random() < 0.25:                             # down past the last page, then up twice: the page-down
        for button in [9] * (count // 4 + 1) + [8, 8]:  # test's edge (first == count) shows only on the way back
            _press(rng, script, model, x0, y, button=button)
    else:
        for _ in range(rng.choice((0, 1, 2, 3, 5))):
            _press(rng, script, model, x0, y)
    ending = rng.choice(endings)
    if ending == "ok" and model.chosen < 0 and count:
        _press(rng, script, model, x0, y, button=0)     # pick the page's first row first
    if ending in ("type", "give up") and mode == 1:
        _type_name(rng, script, x0, y, give_up=ending == "give up")
    elif ending == "ok" and model.chosen >= 0:
        choice = rng.choice(("return", "enter", "button"))
        if choice == "button" and mode != 1:
            script.round(key=0, point=_point_on(rng, x0, y, TYPE_NAME))
        else:
            script.round(key=RETURN if choice == "return" else ENTER)
    elif rng.random() < 0.5:
        script.round(key=BACKSPACE)
    else:
        script.round(key=0, point=_point_on(rng, x0, y, CANCEL))
    assert len(script.schedule.entries) <= 64
    return {SCHEDULE: script.schedule.entries,
            WAIT_SITES: [pc + shift for pc in (KEY_PC, CLICK_PC, RELEASE_PC, TYPE_RELEASE_PC, KEY_DOWN_WAIT_PC,
                                               ESC_UP_WAIT_PC, KEY_UP_WAIT_PC)]}
