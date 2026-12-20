#!/usr/bin/env python3
"""The release build's fix of the emblem dialog's freeze, checked in Hatari (STATUS.md "The emblem dialog's freeze").

    python3 atari/release/emblem_cancel.py     # exit status 0 = the set-up screen survived both cancels

THE BUG (the original's, kept by the pinned builds): on the player set-up screen, keypad 3 opens the emblem file
selector; a cancel answers 0, as a load does, so player_setup_screen still copies the emblem buffer's sprite into the
slot. The buffer is Malloc'd and never filled, and copy_sprite sizes its copy from the sprite's first two bytes: memory
left there by whatever ran before made it a copy of up to 128 KB over the program, and the screen froze with a piece
of the dialog left and the pointer gone. The release build clears the buffer when it allocates it (src/setup.c).

THE CHECK, three boots of build/release/FULL.PRG (smoke.py's machine and helpers):
  1. a plain boot: F2 (new game), keypad 3, a poked click on the selector's cancel button; the set-up screen must be
     redrawn (draw_setup_screen runs) and its loop must still answer (keypad 1 redraws it again). The run also reads
     where emblem_file_buffer was allocated;
  2. dirty memory: the same, with a width x height of 0x7f x 0x7f poked at that address before the set-up screen
     allocates it -- what froze the unfixed build. The same build on the same machine allocates the block at the same
     address; the run checks that it did, else the poke missed and the run proves nothing (exit status 2).
It fails both runs on the unfixed build (STATUS.md), so a fix that goes missing shows here.
  3. a bad file: FLAG001.EMB rewritten with a 127 x 127 sprite header and loaded from the set-up screen; the release
     must answer READ ERROR and the screen still answer keypad 1 (the original copied the sprite some 64 KB over the
     program: a second fix, the checked emblem load, src/files.c load_emblem_bank).
"""
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
from hatari_headless import HeadlessSession                         # noqa: E402

# scancodes: the set-up screen's keys (src/setup.c, setup_key_button)
KEYPAD_1 = 0x6d                                  # SCANCODE_KEYPAD_1: the fourth emblem of the page (a redraw)
KEYPAD_3 = 0x6f                                  # SCANCODE_KEYPAD_3: SETUP_EMBLEM_FILE
# copies of the C's values, which this check cannot read
SELECTOR_COL8, SELECTOR_Y = 0x16, 0x18           # src/files.c EMBLEM_DIALOG_COL8 / EMBLEM_DIALOG_Y
CELL_PIXELS = 8                                  # col8 << CELL_SHIFT
CANCEL_RECT = (80, 97, 38, 49)                   # src/files.c selector_rect_template, id 10 (BUTTON_CANCEL): x, y ranges
CANCEL_X = SELECTOR_COL8 * CELL_PIXELS + (CANCEL_RECT[0] + CANCEL_RECT[1]) // 2
CANCEL_Y = SELECTOR_Y + (CANCEL_RECT[2] + CANCEL_RECT[3]) // 2
SPRITE_SIZE_AT = 4                               # include/misc.h EMBLEM_FILE_FIRST: the sprite's width, height bytes
DIRTY_SIZE = (0x7f, 0x7f)                        # a 64,516-word copy
TAP_SECONDS = 0.15                               # one poked click: down this long, then up
DIALOG_SECONDS = 0.4                             # the selector drawn before the first click
SETTLE_SECONDS = 1.5
NOT_PROVEN = 2                                   # exit status: the dirty poke missed the block
F1 = 0x3b                                        # the selector's first row
BAD_FILE, BAD_FILE_BYTES = "FLAG001.EMB", 0x222  # the only *.EMB on C:, its length as the editor writes it
BAD_HEADER = bytes((0, 0, 0, 4, 0x7f, 0x7f))     # the sprite's offset right, then 127 groups x 127 rows


def boot_and_cancel(name, dirty_at=None):
    """one boot through the cancel: {"alive", "buffer", "failed"} (failed: which step never arrived, else None)"""
    work = smoke.OUT / name
    drive = smoke.stage_drive(name, smoke.RELEASE_PRG)
    argv = smoke.hatari_command() + ["--harddrive", str(drive)]
    session = HeadlessSession(argv, log_path=work / "hatari.log", fifo_path=work / "hatari.fifo", work_dir=work / "work")
    result = {"alive": False, "buffer": None, "failed": None}
    try:
        base = smoke.wait_for_load(session, smoke.RELEASE_PRG)
        if base is None:
            result["failed"] = "FULL.PRG never appeared in RAM"
            return result
        symbols = smoke.c_symbols("release")

        def at(symbol):
            return smoke.runtime(base, symbols[symbol])

        def marker(label, symbol):
            return smoke.arm_marker(session, label, at(symbol))

        def step(key, markers, doing):
            if not smoke.press_until(session, key, markers, doing):
                result["failed"] = doing
                return False
            return True

        menu, setup = marker("menu", "select_poll"), marker("setup", "player_setup_screen")
        selector = marker("selector", "file_selector")
        if not step(None, [menu], "waiting for the main menu"):
            return result
        session.wait(smoke.MENU_SETTLE_SECONDS)
        if dirty_at is not None:
            session.poke(dirty_at + SPRITE_SIZE_AT, *DIRTY_SIZE)
        if not step(smoke.F2, [setup], "pressing F2 (new game)"):
            return result
        session.wait(smoke.MENU_SETTLE_SECONDS)
        result["buffer"] = int.from_bytes(session.savebin("buffer.bin", at("emblem_file_buffer"), 4), "big")
        redrawn = marker("redrawn", "draw_setup_screen")
        session.poke(at("mouse_x"), CANCEL_X >> 8, CANCEL_X & 0xff)
        session.poke(at("mouse_y"), CANCEL_Y >> 8, CANCEL_Y & 0xff)
        if not step(KEYPAD_3, [selector], "pressing keypad 3 (an emblem file)"):
            return result
        session.wait(DIALOG_SECONDS)
        # one poked click can fall between the selector's polls (smoke.click_nothing): tap until the screen is redrawn;
        # a tap after the selector closed lands on no set-up button (they end left of CANCEL_X)
        deadline = time.monotonic() + smoke.STEP_DEADLINE_SECONDS
        while not redrawn.exists() and time.monotonic() < deadline:
            session.require_alive("cancelling the selector")
            session.poke(at("mouse_buttons"), smoke.LEFT_BUTTON)
            session.wait(TAP_SECONDS)
            session.poke(at("mouse_buttons"), 0)
            session.wait(SETTLE_SECONDS)
        answering = marker("answering", "draw_setup_screen")
        result["alive"] = redrawn.exists() and step(KEYPAD_1, [answering], "pressing keypad 1 after the cancel")
        session.screenshot(work / "after_cancel.png")
        return result
    finally:
        session.close()


def boot_and_load_bad():
    """the third boot: FLAG001.EMB on C: rewritten as a right-length file whose emblem header is 127 x 127; F2, keypad
    3, F1 and Return load it. The release must answer READ ERROR and keep the set-up screen alive (keypad 1 redraws it);
    the original copied its sprite into the slot, some 64 KB over the program"""
    work = smoke.OUT / "bad_header"
    drive = smoke.stage_drive("bad_header", smoke.RELEASE_PRG)
    (drive / BAD_FILE).write_bytes(BAD_HEADER + bytes(BAD_FILE_BYTES - len(BAD_HEADER)))
    argv = smoke.hatari_command() + ["--harddrive", str(drive)]
    session = HeadlessSession(argv, log_path=work / "hatari.log", fifo_path=work / "hatari.fifo", work_dir=work / "work")
    result = {"alive": False, "buffer": None, "failed": None}
    try:
        base = smoke.wait_for_load(session, smoke.RELEASE_PRG)
        if base is None:
            result["failed"] = "FULL.PRG never appeared in RAM"
            return result
        symbols = smoke.c_symbols("release")

        def marker(label, symbol):
            return smoke.arm_marker(session, label, smoke.runtime(base, symbols[symbol]))

        def step(key, markers, doing):
            if not smoke.press_until(session, key, markers, doing):
                result["failed"] = doing
                return False
            return True

        menu, setup = marker("menu", "select_poll"), marker("setup", "player_setup_screen")
        selector, message = marker("selector", "file_selector"), marker("read_error", "show_message_wait")
        if not step(None, [menu], "waiting for the main menu"):
            return result
        session.wait(smoke.MENU_SETTLE_SECONDS)
        if not step(smoke.F2, [setup], "pressing F2 (new game)"):
            return result
        session.wait(smoke.MENU_SETTLE_SECONDS)
        if not step(KEYPAD_3, [selector], "pressing keypad 3 (an emblem file)"):
            return result
        session.wait(DIALOG_SECONDS)
        session.key(F1)
        session.wait(SETTLE_SECONDS)
        session.key(smoke.RETURN)
        if not step(None, [message], "loading the bad-header file (READ ERROR expected)"):
            return result
        session.wait(SETTLE_SECONDS)
        redrawn = marker("redrawn", "draw_setup_screen")
        session.poke(smoke.runtime(base, symbols["mouse_buttons"]), smoke.LEFT_BUTTON)   # the message's press
        session.wait(TAP_SECONDS)
        session.poke(smoke.runtime(base, symbols["mouse_buttons"]), 0)
        session.wait(SETTLE_SECONDS)
        answering = marker("answering", "draw_setup_screen")
        result["alive"] = step(KEYPAD_1, [redrawn, answering], "pressing keypad 1 after the READ ERROR")
        session.screenshot(work / "after_bad_header.png")
        return result
    finally:
        session.close()


def report(label, result):
    verdict = "survived" if result["alive"] else "FROZE" if result["failed"] is None or "after" in result["failed"] \
        else f"not reached ({result['failed']})"
    where = f", emblem_file_buffer at {result['buffer']:#x}" if result["buffer"] else ""
    print(f"{label}: {verdict}{where}")


def main():
    smoke.OUT = smoke.PROJECT / "out" / "emblem_cancel"            # stage_drive's folder: this check's own
    plain = boot_and_cancel("plain")
    report("plain boot", plain)
    if not plain["buffer"]:
        return 1
    dirty = boot_and_cancel("dirty", plain["buffer"])
    report(f"dirty memory ({DIRTY_SIZE[0]:#x} x {DIRTY_SIZE[1]:#x} left at {plain['buffer'] + SPRITE_SIZE_AT:#x})", dirty)
    if dirty["buffer"] not in (None, plain["buffer"]):
        print("the block was allocated elsewhere on the second boot: the dirty run proves nothing")
        return NOT_PROVEN
    bad = boot_and_load_bad()
    report("a 127 x 127 emblem file loaded (READ ERROR expected)", bad)
    return 0 if plain["alive"] and dirty["alive"] and bad["alive"] else 1


if __name__ == "__main__":
    sys.exit(main())
