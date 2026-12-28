#!/usr/bin/env python3
"""The emblem editor inside the release FULL.PRG, checked in Hatari against the original's two programs
(STATUS.md, "The editor in FULL.PRG -- steps 4 and 5").

    python3 atari/release/editor_check.py      # exit status 0 = every step reached and everything judged the same

THE RUNS, on smoke.py's machine, each from its own copy of the game's files on C: (EMBLEMES.TOS among them):
  - ORIGINAL: bin/FULL.PRG (its .stx in A: for its copy check), whose menu Pexecs EMBLEMES.TOS;
  - RELEASE: build/release/FULL.PRG, whose menu runs the editor in-process (src/emblem.c, emblem_editor);
  - NO DIR.SPR: the release again, dir.spr taken from C: once the menu is up: F4 must bring the menu straight back;
  - BAD FILES: the release again, FLAG001.EMB rewritten on the host as a file longer than the editor's 600-byte block,
    then as one of the right length with a 127 x 127 sprite header: each load must answer READ ERROR (the original
    read the first past the block and trusted the second's header for every pixel), the editor and the menu alive;
  - PAGING: the release again, five *.EMB on C:: in the load dialog F1 (the first file picked), keypad - twice, then
    F1 must pick the last page's file (its name drawn: the screen changes), F2 (an empty row of that page) keep the
    pick, and Return load it. The original paged down onto an empty page (its test was `first < count`) and
    an empty row cleared the pick, so Return loaded nothing;
  - RELIST: the release again, five *.EMB on C:: in the load dialog F1 picks the first, every *.EMB is deleted on
    the host, F10 lists the files again (none) and Return must load nothing. The original kept the pick through F10,
    so OK returned its slot -- now past the list, an empty name -- and the load answered READ ERROR;
  - QUIT HELD: the release again, the editor left by a click on its quit button held down for QUIT_HOLD_SECONDS: no
    menu button may flash (the quit button lies over the menu's first, the intro and a new game, which a click still
    down when the menu's loop starts would pick), before the click is let go or after.
THE SCRIPT, the same for the first two (keys through Hatari's IKBD, each pressed once and its step's marker waited
for; the pointer and its button poked into the program that reads them -- EMBLEMES.TOS's own globals in the
original, the game's in the release):
  1. the menu, F4: the editor, once its loop runs (the original's pass read at $1007E; the release's editor_loop):
     screen A0;
  2. F2 twice and F3 (the third stock emblem copied in), a palette swatch, three pen dots on the grid (screen D), F5 and
     a fill (screen F), F7 (the fill undone), F6, F10 and "ABC" Return (the name): screen A;
  3. F8: the original asks for the save disk while the game disk is in -- TOUTSPR.PAK renamed on the host drive, a key
     (the release asks for none on a hard disk) -- then
     the file selector: F1 (FLAG001.EMB, the only *.EMB) and Return: the emblem written;
  4. F9 (the emblem cleared), then F4: the selector, F1 and Return: the file read back: screen B;
  5. Esc: the original asks for the game disk (TOUTSPR.PAK put back, a key), the release does not; the menu drawn again; the menu's pointer put in one
     place in both (the original's child moved its own pointer, the in-process editor moves the game's): screen C;
  6. the editor a second time. The release: F4, screen A2, Esc. The original: F4, Backspace (its faster second Pexec
     lets editor_loop see F4 still down, which opens the load dialog: Backspace cancels it and is no editor command),
     Esc.
In the original FULL.PRG's last_key and mouse_buttons are cleared before each return to its menu: the key-up of the
F4 that picked the editor reaches the child's IKBD driver, not FULL.PRG's, so its menu would read F4 again and run
the editor again (a hazard of the original's, by timing: a human lets go before Pexec starts from floppy).
WHAT IS JUDGED:
  - every step's marker reached; no fault (smoke.program_faults);
  - the shown screen's 32000 bytes -- read through the program's screen_front: _v_bas_ad holds the BACK screen after
    a swap -- and the palette registers, at A0, A, B and C, the same in both runs (C but for the release's quit button); within each, B equal to A above
    the buttons' frames (rows 0-168: the save and the load round-trip the emblem and its name);
  - at D and F, the grid alone (the original's fill also colours a column and a row past it): the fill changes it, and the
    filled grid is the same in both;
  - FLAG001.EMB as written, the same 0x222 bytes from both;
  - the release alone: no key or button left down at C (nothing to clear there), the pointer shown there; the game's screen_front, screen_back,
    dir_sprites and emblem_choice_sprites back as they were before F4, and screen_back not the shown screen (the
    hand-back); A2 equal to A0 and the editor's four blocks (emblem_bank, undo_bank, dir.spr, emblemes.spr) at the
    same addresses the second time (all freed: a block kept would move the next ones); in the NO DIR.SPR run, the menu
    back without editor_loop and the game's pointers unchanged; in the QUIT HELD run, no menu choice.
PNGs of each screen are left in out/editor_check/<run>/ for a look.
"""
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
from hatari_headless import HeadlessSession, locate_by_signature   # noqa: E402

EMBLEMES_PRG = smoke.PROJECT / "bin" / "EMBLEMES.TOS"
GAME_DISK_FILE, MOVED_AWAY, DIR_FILE = "TOUTSPR.PAK", "TOUTSPR.OFF", "DIR.SPR"
SAVED_FILE, SAVED_BYTES = "FLAG001.EMB", 0x222     # include/emblem.h EMBLEM_SAVE_BYTES
SCREEN_BYTES = 32000
PALETTE_REGISTERS, PALETTE_BYTES = 0xff8240, 32    # the Shifter's 16 colour words
ROUND_TRIP_BYTES = 169 * 160    # rows 0-168: the grid, the emblem, the stock one, the name; below, the load and save
                                # buttons' frames, redrawn by those commands in colour 10 over the picture's own
# scancodes
BACKSPACE, ESC, RETURN = 0x0e, 0x01, 0x1c
F1, F2, F3, F4, F5, F6, F7, F8, F9, F10 = range(0x3b, 0x45)
NAME_KEYS = (0x1e, 0x30, 0x2e)                                     # A, B, C
# the original's addresses (projects/fmp/names.txt, emblemes/names.txt): FULL.PRG's menu, screen and key, and
# EMBLEMES.TOS's loop pass read (include/emblem.h EDITOR_PASS_PC), selector, prompt and globals
FULL_DRAW_MAIN_MENU, FULL_SCREEN_FRONT, FULL_LAST_KEY = 0x11828, 0x2ab48, 0x2a198
EMB_PASS, EMB_FILE_SELECTOR, EMB_PROMPT = 0x1007e, 0x11740, 0x1136a
EMB_MOUSE_X, EMB_MOUSE_Y, EMB_MOUSE_BUTTONS, EMB_SCREEN_FRONT = 0x14e82, 0x14e84, 0x14e72, 0x15734
# the release's game pointers it must hand back, and the editor's blocks
GAME_POINTERS = ("screen_front", "screen_back", "dir_sprites", "emblem_choice_sprites")
EDITOR_BLOCKS = ("emblem_bank", "undo_bank", "dir_sprites", "emblem_choice_sprites")
POINTER_BYTES = 4
# the editor's screen: src/emblem.c editor_buttons -- the palette (id 3: x from 227, y from 141, PALETTE_SWATCH 16),
# the grid (id 6: from (69, 6), GRID_CELL_PITCH 5)
PALETTE_X0, PALETTE_Y0, SWATCH = 227, 141, 16
PALETTE_SWATCH = (PALETTE_X0 + SWATCH + SWATCH // 2, PALETTE_Y0 + SWATCH + SWATCH // 2)   # row 1, column 1: colour 7
GRID_X, GRID_Y, CELL = 69, 6, 5


def cell(column, row):
    """a point inside the zoomed grid's cell (column, row)"""
    return GRID_X + CELL * column + CELL // 2, GRID_Y + CELL * row + CELL // 2


PEN_DOTS = (cell(3, 4), cell(10, 12), cell(17, 20))
FILL_AT = cell(1, 1)
GRID_COLUMNS, GRID_ROWS = 21, 25                   # include/emblem.h
TAP_SECONDS, STEP_SECONDS = 0.2, 1.0
MENU_POINTER = (160, 100)
KEYPAD_MINUS = 0x4a                                # the file selector's page down
PAGING_FILES = 5                                   # two pages: four rows, then one
RELIST_SECONDS = 3.0                               # for the stale pick's load and READ ERROR (well under a second)
EDITOR_BANK_BYTES = 0x258                          # include/emblem.h: the editor's emblem block
BAD_HEADER = bytes((0, 0, 0, 4, 0x7f, 0x7f))       # the offset right, then a sprite of 127 groups x 127 rows
BAD_FILES = (("long", b"\0\0\0\4\2\x20" + bytes(4 * EDITOR_BANK_BYTES)),       # an emblem header, 4 blocks long
             ("bad-header", BAD_HEADER + bytes(SAVED_BYTES - len(BAD_HEADER))))
QUIT_BUTTON = (34, 179)                            # editor_buttons id 0 (23-46, 168-190), inside the menu's first button
MENU_QUIT_ROWS, MENU_QUIT_BYTES = range(8, 24), range(128, 160)   # the release's own menu button (include/menu.h
                                                   # QUIT_BUTTON_*), its rows and the 16-pixel groups it covers
QUIT_HOLD_SECONDS = 4.0                            # (24-56, 163-193): longer than the menu takes to come back


def in_quit_button(at):
    row, column = divmod(at, SCREEN_BYTES // 200)
    return row in MENU_QUIT_ROWS and column in MENU_QUIT_BYTES


def grid_bytes(screen):
    """the zoomed grid's rows of a screen, the 16-pixel groups it covers"""
    row_bytes = SCREEN_BYTES // 200
    first, end = GRID_X // 16 * 8, ((GRID_X + CELL * GRID_COLUMNS - 1) // 16 + 1) * 8
    return b"".join(screen[row * row_bytes + first:row * row_bytes + end] for row in range(GRID_Y, GRID_Y + CELL * GRID_ROWS))


class Run:
    def __init__(self, name, prg, original, missing=()):
        self.name, self.original, self.work = name, original, smoke.OUT / name
        self.drive = smoke.stage_drive(name, prg)
        self.missing = missing                   # taken away once the menu is up: the release starts only with every file
        argv = smoke.hatari_command(smoke.STX if original else None) + ["--harddrive", str(self.drive)]
        self.session = HeadlessSession(argv, log_path=self.work / "hatari.log", fifo_path=self.work / "hatari.fifo",
                                       work_dir=self.work / "work")
        self.screens, self.palettes, self.facts, self.failed, self.saved, self.faults = {}, {}, {}, None, None, []
        self.symbols = {} if original else smoke.c_symbols("release")
        self.base = self.editor_base = None

    # where things are: the original's at their Ghidra addresses relocated, the release's at its symbols
    def full_at(self, ghidra, symbol):
        return smoke.runtime(self.base, ghidra if self.original else self.symbols[symbol])

    def editor_at(self, ghidra, symbol):
        if self.original:
            return smoke.runtime(self.editor_base, ghidra)
        return smoke.runtime(self.base, self.symbols[symbol])

    def read(self, symbol, length=POINTER_BYTES):
        """a release global's value"""
        return int.from_bytes(self.session.savebin(f"{symbol}.bin", smoke.runtime(self.base, self.symbols[symbol]), length),
                              "big")

    def pointers(self, names):
        return {name: self.read(name) for name in names}

    def marker(self, label, pc):
        return smoke.arm_marker(self.session, label, pc)

    def step(self, key, markers, doing):
        """`key` pressed ONCE, then the markers waited for: smoke.press_until's re-press would reach whatever comes
        next (a Return re-pressed past the editor's last prompt picked the menu's button under the pointer)"""
        if key is not None and self.failed is None:
            self.session.key(key)
        if self.failed is None and not smoke.press_until(self.session, None, markers, doing):
            self.failed = doing
        return self.failed is None

    def keys(self, *scancodes):
        for scancode in scancodes:
            self.session.key(scancode)
            self.session.wait(STEP_SECONDS)

    def tap(self, point):
        """the pointer at `point`, the left button down a moment, then up"""
        x, y = point
        self.session.poke(self.editor_at(EMB_MOUSE_X, "mouse_x"), x >> 8, x & 0xff)      # apart: the release's link
        self.session.poke(self.editor_at(EMB_MOUSE_Y, "mouse_y"), y >> 8, y & 0xff)      # need not keep them adjacent
        self.session.poke(self.editor_at(EMB_MOUSE_BUTTONS, "mouse_buttons"), smoke.LEFT_BUTTON)
        self.session.wait(TAP_SECONDS)
        self.session.poke(self.editor_at(EMB_MOUSE_BUTTONS, "mouse_buttons"), 0)
        self.session.wait(STEP_SECONDS)

    def screen(self, label, in_editor=True):
        """the shown screen's bytes, through the program's screen_front (the editor's own in the original's child:
        _v_bas_ad holds the back one after a swap), and the palette registers"""
        self.session.wait(STEP_SECONDS)
        pointer = self.editor_at(EMB_SCREEN_FRONT, "screen_front") if in_editor else \
            self.full_at(FULL_SCREEN_FRONT, "screen_front")
        base = int.from_bytes(self.session.savebin("screen_front.bin", pointer, POINTER_BYTES), "big")
        self.screens[label] = self.session.savebin(f"screen_{label}.bin", base, SCREEN_BYTES)
        self.palettes[label] = self.session.savebin(f"palette_{label}.bin", PALETTE_REGISTERS, PALETTE_BYTES)
        self.session.screenshot(self.work / f"screen_{label}.png")

    def menu_input_let_go(self):
        """the original's FULL.PRG last_key and mouse_buttons cleared, as a quick release leaves them (the module
        docstring: its child's driver took the key-up)"""
        if self.original:
            self.session.poke(self.full_at(FULL_LAST_KEY, None), 0)
            self.session.poke(self.full_at(smoke.MOUSE_BUTTONS, None), 0)

    def open_editor(self, label):
        """F4 at the menu, once (a second press would land in the editor: the release loads its files first), until
        the editor's loop runs (the original: EMBLEMES.TOS found in RAM first)"""
        if not self.original:
            return self.step(F4, [self.marker(label, self.full_at(0, "editor_loop"))], "waiting for the editor")
        deadline = time.monotonic() + smoke.STEP_DEADLINE_SECONDS
        self.session.key(F4)
        while self.editor_base is None and time.monotonic() < deadline:
            self.session.wait(smoke.LOAD_POLL_SECONDS)
            self.editor_base = locate_by_signature(self.session.savebin("ram.bin", 0, smoke.ST_RAM_BYTES), EMBLEMES_PRG)
        if self.editor_base is None:
            self.failed = "EMBLEMES.TOS never appeared in RAM"
            return False
        return self.step(None, [self.marker(label, self.editor_at(EMB_PASS, None))], "waiting for the editor")

    def boot(self):
        self.base = smoke.wait_for_load(self.session, smoke.ORIGINAL_PRG if self.original else smoke.RELEASE_PRG)
        if self.base is None:
            self.failed = "FULL.PRG never appeared in RAM"
            return False
        menu = self.marker("menu", self.full_at(smoke.MAIN_MENU_LOOP, "select_poll"))
        if not self.step(None, [menu], "waiting for the main menu"):
            return False
        self.session.wait(smoke.MENU_SETTLE_SECONDS)
        return True

    def script(self):
        session = self.session
        if not self.boot():
            return
        if not self.original:
            self.facts["before"] = self.pointers(GAME_POINTERS)
        if not self.open_editor("editor"):
            return
        session.wait(smoke.MENU_SETTLE_SECONDS)
        self.screen("A0")
        if not self.original:
            self.facts["blocks"] = self.pointers(EDITOR_BLOCKS)
        # 2. draw
        self.keys(F2, F2, F3)
        self.tap(PALETTE_SWATCH)
        for dot in PEN_DOTS:
            self.tap(dot)
        self.screen("D")
        self.keys(F5)
        self.tap(FILL_AT)
        self.screen("F")
        self.keys(F7, F6, F10, *NAME_KEYS, RETURN)
        self.screen("A")
        # 3. save: the save disk prompt (the original's alone: the release asks for none on a hard disk), the selector,
        # FLAG001.EMB
        selector = self.marker("save_selector", self.editor_at(EMB_FILE_SELECTOR, "file_selector"))
        if self.original:
            prompt = self.marker("save_prompt", self.editor_at(EMB_PROMPT, "editor_prompt_insert_disk"))
            if not self.step(F8, [prompt], "pressing F8 (save)"):
                return
            (self.drive / GAME_DISK_FILE).rename(self.drive / MOVED_AWAY)
            if not self.step(RETURN, [selector], "passing the save disk prompt"):
                return
        else:
            if not self.step(F8, [selector], "pressing F8 (save, no disk asked for)"):
                return
        session.wait(smoke.MENU_SETTLE_SECONDS)
        self.keys(F1, RETURN)
        session.wait(smoke.MENU_SETTLE_SECONDS)
        saved = self.drive / SAVED_FILE
        self.saved = saved.read_bytes() if saved.exists() else None
        # 4. cleared, then loaded back
        self.keys(F9)
        selector = self.marker("load_selector", self.editor_at(EMB_FILE_SELECTOR, "file_selector"))
        if not self.step(F4, [selector], "pressing F4 (load)"):
            return
        session.wait(smoke.MENU_SETTLE_SECONDS)
        self.keys(F1, RETURN)
        self.screen("B")
        # 5. Esc: the game disk asked for, then the menu
        redrawn = self.marker("menu_again", self.full_at(FULL_DRAW_MAIN_MENU, "draw_main_menu"))
        if self.original:
            prompt = self.marker("game_prompt", self.editor_at(EMB_PROMPT, "editor_prompt_insert_disk"))
            if not self.step(ESC, [prompt], "pressing Esc (quit)"):
                return
            self.menu_input_let_go()
            (self.drive / MOVED_AWAY).rename(self.drive / GAME_DISK_FILE)
            if not self.step(RETURN, [redrawn], "passing the game disk prompt"):
                return
        elif not self.step(ESC, [redrawn], "pressing Esc (quit, no disk asked for)"):
            return
        session.wait(smoke.MENU_SETTLE_SECONDS)
        if not self.original:
            self.facts["pointer_shown"] = self.read("cursor_visible", 1)
            self.facts["held"] = {"last_key": self.read("last_key", 1), "mouse_buttons": self.read("mouse_buttons", 1)}
            self.facts["after"] = self.pointers(GAME_POINTERS)
        x, y = MENU_POINTER
        session.poke(self.full_at(smoke.MOUSE_X, "mouse_x"), x >> 8, x & 0xff)
        session.poke(self.full_at(smoke.MOUSE_Y, "mouse_y"), y >> 8, y & 0xff)
        self.screen("C", in_editor=False)
        # 6. the editor a second time
        menu = self.marker("menu_second", self.full_at(FULL_DRAW_MAIN_MENU, "draw_main_menu"))
        if self.original:
            session.key(F4)
            session.wait(smoke.LOADED_SECONDS / 3)
            session.key(BACKSPACE)
            session.wait(STEP_SECONDS)
            self.menu_input_let_go()
        else:
            if not self.open_editor("editor_second"):
                return
            session.wait(smoke.MENU_SETTLE_SECONDS)
            self.screen("A2")
            self.facts["blocks_second"] = self.pointers(EDITOR_BLOCKS)
        if not self.step(ESC, [menu], "pressing Esc (quit, the second time)"):
            return
        if not self.original:
            session.wait(smoke.MENU_SETTLE_SECONDS)
            self.facts["after_second"] = self.pointers(GAME_POINTERS)

    def script_missing(self):
        """the NO DIR.SPR run: F4, and the menu back without the editor's loop"""
        if not self.boot():
            return
        for file in self.missing:
            (self.drive / file).unlink()
        self.facts["before"] = self.pointers(GAME_POINTERS)
        editor = self.marker("editor", self.full_at(0, "editor_loop"))
        redrawn = self.marker("menu_again", self.full_at(FULL_DRAW_MAIN_MENU, "draw_main_menu"))
        if not self.step(F4, [redrawn, editor], "pressing F4 with dir.spr missing"):
            return
        if editor.exists():
            self.failed = "the editor ran without dir.spr"
            return
        self.session.wait(smoke.MENU_SETTLE_SECONDS)
        self.facts["after"] = self.pointers(GAME_POINTERS)

    def script_quit_held(self):
        """the QUIT HELD run: the quit button clicked and held, then let go; no menu choice made meanwhile"""
        if not self.boot() or not self.open_editor("editor"):
            return
        self.session.wait(smoke.MENU_SETTLE_SECONDS)
        flashed = self.marker("menu_choice", self.full_at(0, "flash_menu_button"))
        redrawn = self.marker("menu_again", self.full_at(FULL_DRAW_MAIN_MENU, "draw_main_menu"))
        x, y = QUIT_BUTTON
        self.session.poke(self.editor_at(EMB_MOUSE_X, "mouse_x"), x >> 8, x & 0xff)
        self.session.poke(self.editor_at(EMB_MOUSE_Y, "mouse_y"), y >> 8, y & 0xff)
        self.session.poke(self.editor_at(EMB_MOUSE_BUTTONS, "mouse_buttons"), smoke.LEFT_BUTTON)
        self.session.wait(QUIT_HOLD_SECONDS)
        self.facts["chose_while_held"] = flashed.exists()
        self.session.poke(self.editor_at(EMB_MOUSE_BUTTONS, "mouse_buttons"), 0)
        if not self.step(None, [redrawn], "waiting for the menu after the quit"):
            return
        self.session.wait(QUIT_HOLD_SECONDS)
        self.facts["chose_after"] = flashed.exists()

    def script_bad_files(self):
        """the BAD FILES run: FLAG001.EMB made, on the host, a file longer than the emblem's block, then one of the
        right length whose emblem header is not one; each loaded (F4, F1, Return) must answer READ ERROR"""
        if not self.boot() or not self.open_editor("editor"):
            return
        self.session.wait(smoke.MENU_SETTLE_SECONDS)
        for label, data in BAD_FILES:
            (self.drive / SAVED_FILE).write_bytes(data)
            message = self.marker(f"read_error_{label}", self.full_at(0, "show_message_wait"))
            selector = self.marker(f"selector_{label}", self.editor_at(EMB_FILE_SELECTOR, "file_selector"))
            if not self.step(F4, [selector], f"pressing F4 (load the {label} file)"):
                return
            self.session.wait(smoke.MENU_SETTLE_SECONDS)
            self.keys(F1)
            if not self.step(RETURN, [message], f"loading the {label} file (READ ERROR expected)"):
                return
            self.session.wait(STEP_SECONDS)
            self.tap(MENU_POINTER)                       # the message's press
            self.session.wait(smoke.MENU_SETTLE_SECONDS)
        menu = self.marker("menu_again", self.full_at(FULL_DRAW_MAIN_MENU, "draw_main_menu"))
        self.step(ESC, [menu], "pressing Esc (quit after the bad files)")

    def load_dialog_over_five_files(self):
        """PAGING_FILES *.EMB on C: (FLAG001.EMB and its copies), the editor opened and its load dialog (F4) shown;
        False when a step failed"""
        for n in range(PAGING_FILES - 1):
            (self.drive / f"COPY{n}.EMB").write_bytes((self.drive / SAVED_FILE).read_bytes())
        if not self.boot() or not self.open_editor("editor"):
            return False
        self.session.wait(smoke.MENU_SETTLE_SECONDS)
        selector = self.marker("selector", self.editor_at(EMB_FILE_SELECTOR, "file_selector"))
        if not self.step(F4, [selector], "pressing F4 (load)"):
            return False
        self.session.wait(smoke.MENU_SETTLE_SECONDS)
        return True

    def script_paging(self):
        """the PAGING run: five *.EMB on C: (FLAG001.EMB's copies); in the load dialog F1 (the first, picked), keypad -
        twice, F2 (the second row of that page), Return: the picked file must load (load_file runs)"""
        if not self.load_dialog_over_five_files():
            return
        loaded = self.marker("loaded", self.full_at(0, "load_file"))
        # keypad - (the selector reads it every pass, so a press pages down for as long as it is held): the release
        # stops at the last page, with one file; the original steps on to an empty page past it. F1 then picks that
        # page's first row -- a file, its name drawn in the field, or (the original) an empty row, nothing drawn
        self.keys(F1, KEYPAD_MINUS, KEYPAD_MINUS)
        self.screen("paged")
        self.keys(F1)
        self.screen("picked")
        self.facts["picked_on_last_page"] = self.screens["picked"] != self.screens["paged"]
        self.keys(F2)                                # an empty row of that page: the release keeps the pick
        self.step(RETURN, [loaded], "pressing Return (the file picked must load)")

    def script_relist(self):
        """the RELIST run: five *.EMB on C:; in the load dialog F1 picks the first, every *.EMB is then deleted on the
        host and F10 lists the files again (none), and Return must load nothing -- no READ ERROR -- before Backspace
        cancels and Esc leaves the editor"""
        if not self.load_dialog_over_five_files():
            return
        message = self.marker("read_error", self.full_at(0, "show_message_wait"))
        self.keys(F1)
        for emblem in self.drive.glob("*.EMB"):
            emblem.unlink()
        self.keys(F10, RETURN)
        self.session.wait(RELIST_SECONDS)
        self.facts["stale_pick_loaded"] = message.exists()
        if message.exists():
            self.tap(MENU_POINTER)                       # the original's READ ERROR dismissed
        self.keys(BACKSPACE)
        menu = self.marker("menu_again", self.full_at(FULL_DRAW_MAIN_MENU, "draw_main_menu"))
        self.step(ESC, [menu], "pressing Esc (quit after the relist)")

    def run(self, script=None):
        try:
            (script or self.script)()
        except SystemExit as died:
            self.failed = str(died)
        finally:
            if self.failed is not None and self.session.alive():
                self.session.screenshot(self.work / "failed.png")
            self.session.close()
        self.faults = smoke.program_faults(self.work / "hatari.log")
        return self


def judge(label, same, detail=""):
    print(f"{label}: {'yes' if same else 'NO'}{detail}")
    return same


def main():
    smoke.OUT = smoke.PROJECT / "out" / "editor_check"
    if smoke.STX is None:
        print("the original .stx is not beside the repository: the original run cannot boot")
        return 2
    original = Run("original", smoke.ORIGINAL_PRG, True).run()
    release = Run("release", smoke.RELEASE_PRG, False).run()
    missing = Run("no_dir_spr", smoke.RELEASE_PRG, False, missing=(DIR_FILE,))
    missing.run(missing.script_missing)
    ok = True
    for run in (original, release, missing):
        print(f"{run.name}: {'every step reached' if run.failed is None else 'FAILED ' + run.failed}"
              f"{'; faults: ' + str(run.faults) if run.faults else ''}")
        ok &= run.failed is None and not run.faults
    for run in (original, release):
        if "A" in run.screens and "B" in run.screens:
            ok &= judge(f"{run.name}: the emblem loaded back equals the one saved (A, B above the frames)",
                        run.screens["A"][:ROUND_TRIP_BYTES] == run.screens["B"][:ROUND_TRIP_BYTES])
    for label in ("A0", "A", "B", "C"):
        if label not in original.screens or label not in release.screens:
            print(f"screen {label}: not taken in both runs")
            ok = False
            continue
        diff = sum(a != b for at, (a, b) in enumerate(zip(original.screens[label], release.screens[label]))
                   if label != "C" or not in_quit_button(at))
        ok &= judge(f"screen {label} the same in both", not diff, f" ({diff} bytes differ)" if diff else "")
        ok &= judge(f"palette at {label} the same in both", original.palettes[label] == release.palettes[label],
                    f" ({original.palettes[label].hex()} / {release.palettes[label].hex()})")
    if all(label in run.screens for run in (original, release) for label in "DF"):
        drawn, filled = grid_bytes(release.screens["D"]), grid_bytes(release.screens["F"])
        ok &= judge("the fill changes the grid", filled != drawn)
        ok &= judge("the filled grid the same in both", filled == grid_bytes(original.screens["F"]))
    else:
        print("screens D, F: not taken in both runs")
        ok = False
    if original.saved is None or release.saved is None:
        print(f"{SAVED_FILE}: not written in both runs")
        ok = False
    else:
        ok &= judge(f"{SAVED_FILE} the same {SAVED_BYTES:#x} bytes from both",
                    original.saved == release.saved and len(release.saved) == SAVED_BYTES)
    facts = release.facts
    if {"before", "after", "held", "blocks", "blocks_second", "after_second"} <= facts.keys():
        ok &= judge("release: no key or button left down on return", not any(facts["held"].values()), f" {facts['held']}")
        ok &= judge("release: the pointer shown on return", facts["pointer_shown"] != 0)
        ok &= judge("release: the game's pointers handed back", facts["after"] == facts["before"],
                    f" {facts['before']} -> {facts['after']}")
        ok &= judge("release: screen_back not the shown screen", facts["after"]["screen_back"] != facts["after"]["screen_front"])
        ok &= judge("release: the second opening drawn as the first (A2, A0)", release.screens.get("A2") == release.screens["A0"])
        ok &= judge("release: the editor's blocks at the same addresses the second time (all freed)",
                    facts["blocks_second"] == facts["blocks"], f" {facts['blocks']} / {facts['blocks_second']}")
        ok &= judge("release: the game's pointers handed back the second time", facts["after_second"] == facts["before"])
    else:
        print("release: its pointers were not all read")
        ok = False
    bad = Run("bad_files", smoke.RELEASE_PRG, False)
    bad.run(bad.script_bad_files)
    print(f"{bad.name}: {'READ ERROR for both, the editor and the menu alive' if bad.failed is None else 'FAILED ' + bad.failed}"
          f"{'; faults: ' + str(bad.faults) if bad.faults else ''}")
    ok &= bad.failed is None and not bad.faults
    paging = Run("paging", smoke.RELEASE_PRG, False)
    paging.run(paging.script_paging)
    print(f"{paging.name}: {'the picked file loaded' if paging.failed is None else 'FAILED ' + paging.failed}"
          f"{'; faults: ' + str(paging.faults) if paging.faults else ''}")
    ok &= paging.failed is None and not paging.faults
    if "picked_on_last_page" in paging.facts:
        ok &= judge("paging: page down stops at the last page (F1 there picks a file)", paging.facts["picked_on_last_page"])
    else:
        ok = False
    relist = Run("relist", smoke.RELEASE_PRG, False)
    relist.run(relist.script_relist)
    print(f"{relist.name}: {'every step reached' if relist.failed is None else 'FAILED ' + relist.failed}"
          f"{'; faults: ' + str(relist.faults) if relist.faults else ''}")
    ok &= relist.failed is None and not relist.faults
    if "stale_pick_loaded" in relist.facts:
        ok &= judge("relist: Return after F10 loads nothing (no stale pick)", not relist.facts["stale_pick_loaded"])
    else:
        ok = False
    held = Run("quit_held", smoke.RELEASE_PRG, False)
    held.run(held.script_quit_held)
    print(f"{held.name}: {'every step reached' if held.failed is None else 'FAILED ' + held.failed}"
          f"{'; faults: ' + str(held.faults) if held.faults else ''}")
    ok &= held.failed is None and not held.faults
    if {"chose_while_held", "chose_after"} <= held.facts.keys():
        ok &= judge("quit held: no menu choice while the click was down", not held.facts["chose_while_held"])
        ok &= judge("quit held: none after it was let go", not held.facts["chose_after"])
    else:
        ok = False
    if {"before", "after"} <= missing.facts.keys():
        before, after = missing.facts["before"], missing.facts["after"]
        # the menu's redraw swaps the two screens once (on the full run the editor's own swap undoes it): as a pair
        screens = ("screen_front", "screen_back")
        ok &= judge("no dir.spr: the game's pointers unchanged (the two screens as a pair)",
                    {before[name] for name in screens} == {after[name] for name in screens}
                    and all(before[name] == after[name] for name in GAME_POINTERS if name not in screens))
    else:
        ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
