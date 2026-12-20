"""Case generators for the editor's seventh batch: editor_loop, the command loop.

editor_loop waits for nothing of its own: each pass reads the pointer and the key (EDITOR_PASS_PC, the pass's
scheduled poll) and runs the command they pick, and a pen stroke spins reading the button (PEN_DRAG_PC) while it is
held. A case is a script of commands, each issued by the stores at one pass's arrival (a function key, a click on a
button, or Space with the pointer on it), after a few idle passes now and then; Esc ends it (quit_confirmed says 1).
The script follows what each command reads after: most end in wait_input_released (FULL.PRG's, its two sites moved
to the editor's copy), released there; undo, the fill tool's or the pen's button when already on, and a click on no
button wait for nothing, so they repeat at each pass while held, until a pass lets go. The pen's stroke: a few polls
of the drag, the pointer moved on the grid or off it, then let go. The name (F10 or its field): input_text_field's
keys (F10 still down at its first read), then Return or Esc. Load and save: gen_emblem6's dialogs (the selector's
script; load's READ ERROR), one of them at most a case (they share the selector's sites); save's disk prompt not
shown (toutspr.pak absent: the prompt has its own cases), and no save with a name typed (the selector's field and
the name's share sites).

The model tracks the per-site arrivals, what is held (the key, the buttons) and the tool (the grid fills or draws);
nothing else changes which reads come next.
"""
import harness
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from world import long, word
from input_script import (ESC, ESC_UP_WAIT_PC, F1, FIELD_KEYS, KEY_DOWN_WAIT_PC, KEY_UP_WAIT_PC, LAST_KEY, MOUSE_BUTTONS,
                          MOUSE_X, RETURN)
from gen_emblem2 import EMBLEM_GROUPS, EMBLEM_HEIGHT, GROUP_BYTES
from gen_emblem4 import GAME_DISK_FILE, SPARE, _noise, _screens
from gen_emblem6 import (BIN, EMBLEM_BANK, EMBLEM_BLOCK, EMBLEM_NAME, EMBLEM_NAME_BYTES, _dialog, _files, editor_selector, held_after,
                         load_dialog, moved)

EDITOR_PASS_PC, PEN_DRAG_PC = 0x1007e, 0x1049a
INPUT_BUTTONS_WAIT_PC, INPUT_KEY_WAIT_PC = 0x1954a, 0x19550          # FULL.PRG's wait_input_released, moved
SCREEN_BACK, UNDO_BANK, EMBLEM_CHOICES, STOCK_INDEX = 0x15738, 0x15722, 0x1572a, 0x1572e
UNDO_BLOCK, STOCK_BANK = 0xd1000, 0xd2000
BANK_BLOCK_BYTES = 0x400                              # each bank's block: its 600 bytes and noise past
SPACE, LEFT = 0x39, 2
# editor_buttons ($14CA4): (id, x_min, x_max, y_min, y_max)
BUTTONS = ((0, 23, 46, 168, 190), (1, 63, 86, 168, 189), (2, 159, 182, 168, 190), (3, 227, 311, 141, 191),
           (4, 87, 110, 168, 189), (5, 111, 134, 168, 189), (6, 69, 178, 6, 134), (7, 238, 270, 20, 50),
           (8, 135, 158, 168, 189), (9, 211, 238, 19, 50), (10, 270, 300, 19, 50), (11, 199, 214, 173, 187),
           (12, 62, 189, 153, 163))
QUIT, LOAD, SAVE, PALETTE, FILL_TOOL, PEN, GRID, COPY_STOCK, UNDO, PREVIOUS, NEXT, CLEAR, NAME = range(13)
NOWHERE = -1
KEY_OF = {PREVIOUS: F1, NEXT: F1 + 1, COPY_STOCK: F1 + 2, LOAD: F1 + 3, FILL_TOOL: F1 + 4, PEN: F1 + 5, UNDO: F1 + 6,
          SAVE: F1 + 7, CLEAR: F1 + 8, NAME: F1 + 9}
OTHER_KEYS = (0x10, 0x1c, 0x48, F1 + 10, F1 + 10)    # 'a', Return, up, and the key after F10 (0x45): no command
OTHER_KEY = -2                                        # a pass with one of them down: nothing, again at each pass
COMMANDS = (PALETTE, PALETTE, FILL_TOOL, PEN, GRID, GRID, GRID, COPY_STOCK, UNDO, PREVIOUS, NEXT, CLEAR, NAME,
            NOWHERE, OTHER_KEY, LOAD, SAVE)


def _hit(point):
    """find_rect_at's answer: the first rectangle holding `point`, or NOWHERE"""
    return next((b[0] for b in BUTTONS if b[1] <= point[0] <= b[2] and b[3] <= point[1] <= b[4]), NOWHERE)


def _point_on(rng, command):
    """a point find_rect_at gives `command` for (NOWHERE: on none)"""
    while True:
        if command == NOWHERE:
            point = rng.randrange(0, 320), rng.randrange(0, 200)
        else:
            rect = BUTTONS[command]
            point = rng.randint(rect[1], rect[2]), rng.randint(rect[3], rect[4])
        if _hit(point) == command:
            return point


class Run:
    """the case's schedule: stores at per-site arrivals (EMBLEMES.TOS addresses, the load shift in), what is held"""

    def __init__(self, rng, shift):
        self.rng, self.shift, self.entries, self.sites = rng, shift, [], set()
        self.arrivals, self.key, self.buttons, self.fill_tool, self.repeating = {}, 0, 0, False, False

    def arrive(self, site, count=1):
        self.arrivals[site] = self.arrivals.get(site, 0) + count
        self.sites.add(site)

    def store(self, site, address, value, width=1):
        self.entries.append({"pc": site + self.shift, "nth": self.arrivals[site], "addr": address + self.shift,
                             "width": width, "value": value})

    def hold(self, site, key, buttons, point=None):
        """the stores at `site`'s latest arrival that set the key, the buttons and the pointer"""
        if key != self.key:
            self.store(site, moved(LAST_KEY), key)
        if buttons != self.buttons:
            self.store(site, moved(MOUSE_BUTTONS), buttons)
        if point:
            self.store(site, moved(MOUSE_X), (point[0] & 0xffff) << 16 | (point[1] & 0xffff), width=4)
        self.key, self.buttons = key, buttons

    def idle(self):
        return self.rng.choice((0, 0, 1, 3))

    def release(self):
        """wait_input_released: until no button, then no key (a key down starts it over): let go after a few polls"""
        buttons_site, key_site = moved(INPUT_BUTTONS_WAIT_PC), moved(INPUT_KEY_WAIT_PC)
        idle = self.idle()
        if self.buttons:
            self.arrive(buttons_site, idle)
        elif self.key:
            self.arrive(buttons_site, idle)
            self.arrive(key_site, idle)
        self.arrive(buttons_site)
        self.hold(buttons_site, 0, 0)
        self.arrive(key_site)

    def issue(self, command):
        """a pass that picks `command`, after a few idle passes (a repeating command's first let go)"""
        if self.repeating:
            self.arrive(EDITOR_PASS_PC, self.idle())       # it ran again at each
            self.arrive(EDITOR_PASS_PC)
            self.hold(EDITOR_PASS_PC, 0, 0)
            self.repeating = False
        self.arrive(EDITOR_PASS_PC, self.idle())
        self.arrive(EDITOR_PASS_PC)
        if command == OTHER_KEY:
            self.hold(EDITOR_PASS_PC, self.rng.choice(OTHER_KEYS), 0)
            return
        if command == QUIT:
            how = self.rng.choice(("key", "key", "click"))
        else:
            how = self.rng.choice(("key", "click", "space")) if command in KEY_OF else self.rng.choice(("click", "space"))
        if how == "key":
            self.hold(EDITOR_PASS_PC, ESC if command == QUIT else KEY_OF[command], 0)
            return None
        point = _point_on(self.rng, command)
        self.hold(EDITOR_PASS_PC, SPACE if how == "space" else 0, LEFT if how == "click" else 0, point)
        return point

    def stroke(self, start):
        """the pen's drag from `start`: polls with the pointer moved on the grid (along its row half the time: a move
        across only re-plots too), off it, or not, then let go"""
        point = start
        for _ in range(self.rng.choice((0, 1, 2, 4))):
            self.arrive(PEN_DRAG_PC, self.idle())
            self.arrive(PEN_DRAG_PC)
            moved = _point_on(self.rng, GRID if self.rng.random() < 0.8 else NOWHERE)
            if self.rng.random() < 0.5 and _hit((moved[0], point[1])) == GRID:
                moved = moved[0], point[1]
            point = moved
            self.hold(PEN_DRAG_PC, self.key, self.buttons, point)
        self.arrive(PEN_DRAG_PC, self.idle())
        self.arrive(PEN_DRAG_PC)
        self.hold(PEN_DRAG_PC, 0, 0)

    def type_name(self):
        """input_text_field's run: a key down still (F10) seen and let go, a few keys, then Return or Esc"""
        down, up, esc_up = moved(KEY_DOWN_WAIT_PC), moved(KEY_UP_WAIT_PC), moved(ESC_UP_WAIT_PC)
        for site in (down, up, esc_up):
            self.sites.add(site)
        if self.key:
            self.arrive(down)
            self.arrive(up)
            self.hold(up, 0, self.buttons)
        for key in [self.rng.choice(FIELD_KEYS) for _ in range(self.rng.randrange(0, 4))] + [None]:
            last = key is None
            key = self.rng.choice((RETURN, RETURN, ESC)) if last else key
            self.arrive(down)
            self.hold(down, key, self.buttons)
            if key == ESC:
                self.arrive(esc_up)
                self.hold(esc_up, 0, self.buttons)
            elif not last:
                self.arrive(up)
                self.hold(up, 0, self.buttons)

    def merge(self, entries, sites):
        """a dialog's run (gen_emblem6's: shifted, its own sites): its stores, and what it leaves held"""
        self.entries += entries
        self.sites |= {site - self.shift for site in sites}
        self.key, self.buttons = held_after(entries, self.shift)


def _script(rng, shift, emblems, handles):
    """(the schedule's entries, its sites, more pokes) of a run of commands, Esc at the end"""
    run, pokes = Run(rng, shift), {}
    dialog = rng.choice((None, None, LOAD, SAVE))
    commands = [rng.choice([c for c in COMMANDS if c not in (LOAD, SAVE)]) for _ in range(rng.randrange(1, 9))]
    if dialog is not None:
        commands.insert(rng.randrange(len(commands) + 1), dialog)
        if dialog == SAVE:
            commands = [c for c in commands if c != NAME]
    for command in commands:
        point = run.issue(command)
        if command in (NOWHERE, OTHER_KEY) or command == UNDO or (command == FILL_TOOL and run.fill_tool) or \
                (command == PEN and not run.fill_tool):
            run.repeating = True                           # no wait: it runs again at each pass while held
            continue
        if command == FILL_TOOL or command == PEN:
            run.fill_tool = command == FILL_TOOL
        elif command == GRID and not run.fill_tool:
            run.stroke(point)
        elif command == NAME:
            run.type_name()
        elif command == LOAD:
            entries, sites, more = load_dialog(rng, shift, emblems, handles)
            run.merge(entries, sites)
            pokes.update(more)
        elif command == SAVE:
            entries, sites, _, _ = editor_selector(rng, shift, len(emblems), 1)
            run.merge(entries, sites)
        run.release()
    run.issue(QUIT)
    return run.entries, sorted(site + shift for site in run.sites), pokes


def _emblem_bank(rng):
    """a 600-byte emblem bank as main lays it out (its sprite at +4, 32 x 32), then noise: the original's FLAG001.EMB
    or noise pixels (undo copies a bank over the emblem, so the undo bank is one too)"""
    if rng.random() < 0.3:
        bank = (BIN / "FLAG001.EMB").read_bytes()
    else:
        bank = long(4) + bytes((EMBLEM_GROUPS, EMBLEM_HEIGHT)) + _noise(rng, EMBLEM_GROUPS * GROUP_BYTES * EMBLEM_HEIGHT)
    return bank + _noise(rng, BANK_BLOCK_BYTES - len(bank))


@case("editor_loop", count=80, poison=False, max_insns=400_000_000)
def editor_loop(rng, shift):
    while True:
        emblems, files = _files(rng, room=0x240)
        files.append((GAME_DISK_FILE, b"\0" * 16))
        staged, handles = harness.stage_files(files, absent=(GAME_DISK_FILE,))   # no save disk prompt
        pokes = {**_screens(rng, shift), **_dialog(rng, shift), **staged}
        name = bytes(rng.randrange(0x41, 0x5b) for _ in range(rng.randrange(0, 17)))
        pokes.update({SCREEN_BACK + shift: long(SPARE),                              # screen_back: the hidden screen
                      EMBLEM_BANK + shift: long(EMBLEM_BLOCK), EMBLEM_BLOCK: _emblem_bank(rng),
                      UNDO_BANK + shift: long(UNDO_BLOCK), UNDO_BLOCK: _emblem_bank(rng),
                      EMBLEM_CHOICES + shift: long(STOCK_BANK), STOCK_BANK: (BIN / "EMBLEMES.SPR").read_bytes(),
                      STOCK_INDEX + shift: word(rng.randrange(0, 12)),
                      EMBLEM_NAME + shift: name + b"\0" + _noise(rng, EMBLEM_NAME_BYTES - len(name) - 1),
                      moved(MOUSE_BUTTONS) + shift: b"\0", moved(LAST_KEY) + shift: b"\0"})
        entries, sites, more = _script(rng, shift, emblems, handles)
        if len(entries) > 64 or len(sites) > 16:
            continue
        pokes.update(more)
        pokes.update({SCHEDULE: entries, WAIT_SITES: sites})
        yield [], pokes
