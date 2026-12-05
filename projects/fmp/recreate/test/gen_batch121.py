"""Case generators for batch 121: player_setup_screen, the player set-up screen.

A case is a script of the screen's passes. Each pass polls MOUSE_BUTTONS at SETUP_INPUT_PC (LAST_KEY is read in the
same pass), so every input is a store at one of that site's arrivals: a key (keypad, F1, Esc / Enter / Control, or
one that is no button) or a right click on a button (or off them all). A Setup model follows the slot, the page, the
used slots and the redraw flag, which the original sets on most buttons and never clears: before it is set an input
stays down into the next pass (it is let go there); once it is, every input is followed by the redraw and its release
wait (SETUP_RELEASE_PC), the input let go at the wait's first poll or held a few polls (now and then traded for the
left button, which the wait also spins on). At most one emblem file (choose_emblem_file:
batch 112's selector script, the button's input let go at the selector's first poll) and one name typed
(input_text_field, as batch 37 drives it: the button's input let go at its first wait) per case. The script ends with
done once two slots are used (or more), then the last picture's waits: the buttons let go, then a press some frames
in, the done key still down, or the 1000 frames run out.

The script is run once by the original (the oracle) before it is a case: one it does not finish is dropped, and a
store whose arrival never comes is taken out (the oracle refuses a schedule that names one). Not by the C, as batch
97's turns are: under a mutant that run would be the mutant's, and it drops the very scripts that tell it apart. The
screen's files are the game's (select3.pak, emblemes.spr); the emblem files are staged with a sprite of an emblem's
size. Host only (choose_emblem_file and input_text_field are).
"""
from pathlib import Path

import harness
import catalog
import emu  # noqa: E402  (on the path once harness is imported)
from recreate_kit import project
from recreate_kit.batch.cases import HW_SEED, SCHEDULE, WAIT_SITES, case
from gen_batch14 import EMBLEM_BANK, _noise
from gen_batch23 import _scene
from gen_batch38 import SWAP_VBL_WAIT_PC, _flip
from gen_batch37 import ESC_UP_WAIT_PC, FIELD_KEYS, KEY_DOWN_WAIT_PC, KEY_UP_WAIT_PC
from gen_batch112 import selector_script
from gen_batch113 import DIALOG_Y, EMBLEM_COL8, EMBLEM_FILE_BUFFER, EMBLEM_FILE_BYTES, EMBLEMS
EMBLEM_FILE_FIRST = 4                                 # the one-entry bank's offset: the emblem's header
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import long

BIN = Path(__file__).resolve().parents[2] / "bin"
MOUSE_X = 0x2a1ac                                     # then MOUSE_Y: one long store moves the pointer
PAK_SCREEN_BUFFER, PAK_BUFFER, EMBLEM_SPRITES = 0x2ab4c, 0xa0000, 0x2ad56
SCREEN_FILES = (("select3.pak", "SELECT3.PAK"), ("emblemes.spr", "EMBLEMES.SPR"))   # as the program opens them
SETUP_INPUT_PC, SETUP_RELEASE_PC, SETUP_LEFT_PC, SETUP_LEAVE_PC = 0x1d95c, 0x1dd16, 0x1dd3a, 0x1dd44
LEAVE_FRAMES = 1000
RIGHT, LEFT = 2, 1
# the buttons ($29C82, find_rect_at's table): id -> x0, x1, y0, y1 (the first in the table wins on a shared edge)
BUTTONS = {0: (0x10, 0x30, 0x50, 0x70), 1: (0x40, 0x60, 0x50, 0x70), 2: (0x70, 0x90, 0x50, 0x70), 3: (0xa0, 0xc0, 0x50, 0x70),
           4: (0x10, 0x30, 0x78, 0x98), 5: (0x40, 0x60, 0x78, 0x98), 6: (0x10, 0x30, 0x20, 0x40), 7: (0x40, 0x60, 0x20, 0x40),
           8: (0x70, 0x90, 0x20, 0x40), 9: (0xa0, 0xc0, 0x20, 0x40), 10: (0x10, 0x30, 0xa0, 0xc0), 11: (0x40, 0x60, 0xa0, 0xc0),
           12: (0x70, 0x90, 0x78, 0x98), 13: (0xa0, 0xc0, 0x78, 0xc0), 14: (0x20, 0x98, 0x0c, 0x1c), 15: (0x70, 0x90, 0xa0, 0xc0)}
MISSES = ((5, 5), (0xd0, 0x30), (0x100, 0xc0), (0x34, 0x48))   # off every button
PICKS, SLOT_FIRST, HUMANS, COMPUTERS, FILE, DONE, NAME, TIME = range(6), 6, 10, 11, 12, 13, 14, 15
KP = {"4": 0x6a, "5": 0x6b, "6": 0x6c, "+": 0x4e, "1": 0x6d, "2": 0x6e, "7": 0x67, "8": 0x68, "9": 0x69, "-": 0x4a,
      "3": 0x6f, "0": 0x70, ".": 0x71}
KEYS = {0: KP["4"], 1: KP["5"], 2: KP["6"], 3: KP["+"], 4: KP["1"], 5: KP["2"], 6: KP["7"], 7: KP["8"], 8: KP["9"],
        9: KP["-"], FILE: KP["3"], TIME: KP["."], NAME: 0x3b}
ESC, ENTER, CONTROL, RETURN = 0x01, 0x72, 0x1d, 0x1c
NO_BUTTON_KEYS = (0x39, 0x3c, 0x1c, 0x66, 0x73)       # space, F2, Return, the keypad's neighbours: polled again at once
EMBLEM_SPRITE = bytes([2, 31])                        # an emblem, as emblemes.spr's: 2 words wide, 31 rows
HEAP_BASE = 0x58000                                   # project.toml's: the emblem file's block, Malloc'd first
EMBLEM_ENDINGS = ("ok", "ok", "cancel")
SETTLE_INSNS = 400_000_000                            # the case's own cap


class Setup:
    """the script being built and the screen as the original will have it"""

    def __init__(self, rng, shift):
        self.rng, self.shift, self.entries = rng, shift, []
        self.arrivals = {SETUP_INPUT_PC: 0, SETUP_RELEASE_PC: 0, SETUP_LEFT_PC: 0, SETUP_LEAVE_PC: 0,
                         KEY_DOWN_WAIT_PC: 0, KEY_UP_WAIT_PC: 0, ESC_UP_WAIT_PC: 0}
        self.slot, self.computers, self.redraw, self.used = 0, False, False, [False] * 4
        self.held_key, self.held_click = 0, False
        self.selector = None                          # the emblem file's selector script (pokes), when one ran

    def store(self, pc, addr, width, value, nth=None):
        self.entries.append({"pc": pc + self.shift, "nth": nth or self.arrivals[pc], "addr": addr + self.shift,
                             "width": width, "value": value})

    def let_go(self, pc, spin=0):
        """the input let go at the next arrival at `pc` (`spin` arrivals more: still down at those)"""
        self.arrivals[pc] += 1 + spin
        self.store(pc, LAST_KEY, 1, 0)
        self.store(pc, MOUSE_BUTTONS, 1, 0)
        self.held_key, self.held_click = 0, False

    def press(self, button, how=None):
        """the next pass's input for `button` (a key or a right click on it), after a few idle passes"""
        self.arrivals[SETUP_INPUT_PC] += 1 + self.rng.choice((0, 0, 1, 3))
        toggles = button == (HUMANS if self.computers else COMPUTERS)   # keypad 0 turns to the other page
        if how is None:
            keyed = button in KEYS or button == DONE or toggles
            how = "key" if keyed and self.rng.random() < 0.6 else "click"
        if how == "click":
            self.store(SETUP_INPUT_PC, MOUSE_X, 4, _point(*_on_button(self.rng, button)))
            self.store(SETUP_INPUT_PC, MOUSE_BUTTONS, 1, RIGHT)
            self.held_click = True
            return
        key = {HUMANS: KP["0"], COMPUTERS: KP["0"], DONE: self.rng.choice((ESC, ENTER, CONTROL))}.get(button, KEYS.get(button))
        self.store(SETUP_INPUT_PC, MOUSE_BUTTONS, 1, 0)
        self.store(SETUP_INPUT_PC, LAST_KEY, 1, key)
        self.held_key, self.held_click = key, False

    def nothing(self, kind=None):
        """an input that is no button: a key polled again at once, a left click (the key read instead), or a right
        click off every button (the random draws, and the redraw once the flag is set)"""
        self.arrivals[SETUP_INPUT_PC] += 1 + self.rng.choice((0, 0, 1))
        kind = kind or self.rng.choice(("key", "left", "miss"))
        if kind == "miss":
            self.store(SETUP_INPUT_PC, MOUSE_X, 4, _point(*self.rng.choice(MISSES)))
        if kind == "key":
            self.store(SETUP_INPUT_PC, LAST_KEY, 1, self.rng.choice(NO_BUTTON_KEYS))
        else:
            self.store(SETUP_INPUT_PC, LAST_KEY, 1, 0)
            self.store(SETUP_INPUT_PC, MOUSE_BUTTONS, 1, RIGHT if kind == "miss" else LEFT)
        self.after(redraws=kind == "miss" and self.redraw)

    def after(self, redraws):
        """a button's input done with: the redraw's release wait, or else let go at the next pass"""
        if redraws:                                   # a press's input is down for sure: the wait may spin on it
            self.redraw = True
            down = self.held_key or self.held_click
            spin = self.rng.choice((0, 1, 3)) if down else 0
            if spin and self.rng.random() < 0.4:      # the press traded for the LEFT button during the wait: still down
                self.arrivals[SETUP_RELEASE_PC] += 1
                self.store(SETUP_RELEASE_PC, LAST_KEY, 1, 0)
                self.store(SETUP_RELEASE_PC, MOUSE_BUTTONS, 1, LEFT)
                spin -= 1
            self.let_go(SETUP_RELEASE_PC, spin)
        else:
            self.let_go(SETUP_INPUT_PC)

    def act(self, button):
        self.press(button)
        if button in PICKS:
            self.used[self.slot] = True
        elif SLOT_FIRST <= button < SLOT_FIRST + 4:
            if button - SLOT_FIRST == self.slot:
                self.used[self.slot] = False
            self.slot = button - SLOT_FIRST
        elif button in (HUMANS, COMPUTERS):
            self.computers = button == COMPUTERS
        elif button == FILE:
            self._emblem_file()
        elif button == NAME:
            if not self.used[self.slot]:
                self.after(redraws=self.redraw)
                return
            self._name()
        self.after(redraws=True)

    def _emblem_file(self):
        names = self.rng.sample(EMBLEMS, self.rng.choice((1, 2, 4, 6)))
        script = selector_script(self.rng, self.shift, EMBLEM_COL8 * 8, DIALOG_Y, len(names), 0, EMBLEM_ENDINGS)
        # the button's input let go at the selector's first poll (before its first round's stores, at the same arrival)
        let_go = [{"pc": script[WAIT_SITES][0], "nth": 1, "addr": addr + self.shift, "width": 1, "value": 0}
                  for addr in (LAST_KEY, MOUSE_BUTTONS)]
        self.entries += let_go + script[SCHEDULE]
        self.selector = (names, script[WAIT_SITES])
        self.used[self.slot] = True                   # cancelled too: choose_emblem_file gives 0, the block's emblem taken
        self.held_key, self.held_click = 0, False

    def _name(self):
        """input_text_field: the button's input let go at its first wait, a few keys, then Return, Enter or Esc"""
        self.let_go(KEY_DOWN_WAIT_PC)
        for key in [self.rng.choice(FIELD_KEYS) for _ in range(self.rng.randrange(0, 3))]:
            self.arrivals[KEY_DOWN_WAIT_PC] += 1
            self.store(KEY_DOWN_WAIT_PC, LAST_KEY, 1, key)
            self.arrivals[KEY_UP_WAIT_PC] += 1 + self.rng.choice((0, 1))
            self.store(KEY_UP_WAIT_PC, LAST_KEY, 1, 0)
        last = self.rng.choice((RETURN, ENTER, ESC))
        self.arrivals[KEY_DOWN_WAIT_PC] += 1
        self.store(KEY_DOWN_WAIT_PC, LAST_KEY, 1, last)
        if last == ESC:
            self.arrivals[ESC_UP_WAIT_PC] += 1
            self.store(ESC_UP_WAIT_PC, LAST_KEY, 1, 0)
        self.held_key = last if last != ESC else 0

    def done(self):
        """done with two slots or more used: the loop ends, the input still down into the last picture's waits"""
        self.press(DONE)
        if self.redraw:                               # the done button redraws too, and waits for the input let go
            self.let_go(SETUP_RELEASE_PC)
        self.arrivals[SETUP_LEFT_PC] += 1
        if not self.held_click and self.rng.random() < 0.3:   # a button pressed again during the last redraw
            self.store(SETUP_LEFT_PC, MOUSE_BUTTONS, 1, self.rng.choice((1, 2, 3)))
            self.held_click = True
        if self.held_click:
            self.arrivals[SETUP_LEFT_PC] += self.rng.choice((1, 2, 4))
        self.store(SETUP_LEFT_PC, MOUSE_BUTTONS, 1, 0)
        ending = self.rng.choice(("held", "press", "press", "frames") if self.held_key else ("press", "press", "frames"))
        if ending == "held":
            return
        self.store(SETUP_LEFT_PC, LAST_KEY, 1, 0)
        if ending == "press":
            self.store(SETUP_LEAVE_PC, self.rng.choice((LAST_KEY, MOUSE_BUTTONS)), 1, self.rng.choice((1, 2, 0x39)),
                       nth=self.rng.choice((1, 2, 5, self.rng.randrange(1, LEAVE_FRAMES))))


def _point(x, y):
    return (x & 0xffff) << 16 | (y & 0xffff)


def _on_button(rng, button):
    """a point find_rect_at gives `button` for: inside it and inside no button before it"""
    x0, x1, y0, y1 = BUTTONS[button]
    while True:
        x, y = rng.choice((x0, x1, rng.randint(x0, x1))), rng.choice((y0, y1, rng.randint(y0, y1)))
        if next(b for b, (a0, a1, b0, b1) in BUTTONS.items() if a0 <= x <= a1 and b0 <= y <= b1) == button:
            return x, y


def _emblem_file(rng, name):
    """an .EMB as player_setup_screen reads it: the one-entry bank's offset, an emblem's sprite, the player's name"""
    data = bytearray(long(4) + EMBLEM_SPRITE + _noise(rng, EMBLEM_FILE_BYTES - 6))
    player = name.split(".")[0].encode()[:12] + b"\0"
    data[0x202:0x202 + len(player)] = player
    return bytes(data)


FILE_EVERY = 4                                        # every fourth case takes an emblem file, the page alternating
PIN_EVERY = 5                                         # of every five cases, one starts quiet and one chooses slot 3
QUIET_STARTS = ("miss", "done", "name")               # buttons that leave the screen as it is: the redraw flag not set


def _quiet_start(setup, how):
    """a first button that redraws nothing: a click off them all, done with no player, the name of an unused slot"""
    if how == "miss":
        setup.nothing("miss")
    elif how == "done":
        setup.press(DONE)
        setup.after(redraws=False)
    else:
        setup.act(NAME)


def _script(rng, shift, n):
    """a few buttons, then done with two slots used or more"""
    setup = Setup(rng, shift)
    budget = {FILE: 1, NAME: 1}
    if n % PIN_EVERY == 2:
        _quiet_start(setup, QUIET_STARTS[(n // PIN_EVERY) % len(QUIET_STARTS)])
    elif n % PIN_EVERY == 3:
        setup.act(SLOT_FIRST + 3)
    if n % FILE_EVERY == 0:
        if (n // FILE_EVERY) % 2:
            setup.act(COMPUTERS)
        setup.act(FILE)
        budget[FILE] = 0
    sweep = rng.choice((None, None, "pages", "time"))
    if sweep == "pages":                              # keypad 0 to the computers' page and back (the humans' at first)
        for button in (COMPUTERS, HUMANS):
            setup.press(button, how="key")
            setup.computers = button == COMPUTERS
            setup.after(redraws=True)
    elif sweep == "time":                             # the turn time round past 9, back to 1
        for _ in range(rng.choice((7, 8))):
            setup.act(TIME)
    for _ in range(rng.choice((2, 3, 4, 5, 6))):
        if rng.random() < 0.15:
            setup.nothing()
            continue
        button = rng.choice((*PICKS, *PICKS, SLOT_FIRST, SLOT_FIRST + 1, SLOT_FIRST + 2, SLOT_FIRST + 3, HUMANS, COMPUTERS,
                             FILE, NAME, NAME, TIME, DONE))
        if button in budget:
            if not budget[button]:
                continue
            budget[button] -= 1
        if button == FILE and not setup.computers and rng.random() < 0.5:
            setup.act(COMPUTERS)                      # on the computers' page the file's slot becomes a computer
        if button == DONE:                            # too few players: polled on (no redraw of its own)
            if sum(setup.used) >= 2:
                continue
            setup.press(DONE)
            setup.after(redraws=setup.redraw)
            continue
        setup.act(button)
    for slot in range(4):                             # two slots at least, each picked an emblem
        if sum(setup.used) >= 2:
            break
        if not setup.used[slot]:
            if setup.slot != slot:
                setup.act(SLOT_FIRST + slot)
            setup.act(rng.choice(PICKS))
    setup.done()
    return setup


def _staged(rng, setup):
    files = [(name, (BIN / disk).read_bytes()) for name, disk in SCREEN_FILES]
    if setup.selector:
        files += [(name, _emblem_file(rng, name)) for name in setup.selector[0]]
    staged, _ = harness.stage_files(files)
    return staged


def _original_arrivals(pokes, schedule, sites):
    """the original's arrivals at each site under the script (the oracle, not the C under test: a mutant must not shape
    its own cases), or None when it does not finish -- a store that never came due is the one refusal let through"""
    image = harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)})
    try:
        _, _, out = emu.run(image, catalog.BY_NAME["player_setup_screen"].entry, dict(project.current().batch.entry_regs),
                            max_insns=SETTLE_INSNS, schedule=schedule, wait_sites=sites, hw_seed=pokes.get(HW_SEED))
        return list(out["sched_site_arrivals"])
    except RuntimeError as refusal:
        if "did not reach rts" in str(refusal) or "never came due" not in str(refusal) or "has no model" in str(refusal):
            return None
    return [emu._LIB.osh_sched_site_arrivals(i) for i in range(len(sites))]


def _settle(rng, shift, pokes, setup):
    """the swaps' tick; the original says whether the script runs to the end and which stores came due"""
    _flip(rng, shift, pokes, ticking=True, schedule=setup.entries)
    base = pokes[SCHEDULE]
    sites = sorted({e["pc"] for e in base} | {pc + shift for pc in setup.arrivals} | {SWAP_VBL_WAIT_PC + shift}
                   | set(setup.selector[1] if setup.selector else ()))
    if len(sites) > 16 or len(base) > emu.SCHED_MAX:
        return None
    arrivals = _original_arrivals(pokes, base, sites)
    if arrivals is None:
        return None
    polls = dict(zip(sites, arrivals))
    if not polls[SETUP_LEAVE_PC + shift]:             # the loop never ended: the script is not the screen's
        return None
    reached = {pc for pc, count in polls.items() if count}
    pokes[SCHEDULE] = [e for e in base if (e.get("every") or e["nth"] <= polls[e["pc"]]) and e["pc"] in reached]
    pokes[WAIT_SITES] = sorted(reached)
    return pokes


@case("player_setup_screen", count=60, poison=False, max_insns=SETTLE_INSNS)
def player_setup_screen(rng, shift):
    for n in range(1 << 30):
        if shift:
            return
        setup = _script(rng, shift, n)
        _, pokes = _scene(rng, shift)
        pokes.update(_staged(rng, setup))
        pokes.update({PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER), EMBLEM_SPRITES + shift: long(EMBLEM_BANK),
                      EMBLEM_BANK: _noise(rng, 0x820), EMBLEM_FILE_BUFFER + shift: long(rng.randrange(1 << 32)),
                      LAST_KEY + shift: b"\0", MOUSE_BUTTONS + shift: b"\0", MOUSE_X + shift: long(0),
                      harness.OS_RANDOM_VALUE: long(rng.randrange(1 << 24))})
        # the block's stale bytes an emblem's (a file cancelled still has its emblem copied, from the header on)
        heap = bytearray(pokes[HEAP_BASE])
        heap[EMBLEM_FILE_FIRST:EMBLEM_FILE_FIRST + 2] = EMBLEM_SPRITE
        pokes[HEAP_BASE] = bytes(heap)
        if _settle(rng, shift, pokes, setup) is None:
            continue
        yield [], pokes
