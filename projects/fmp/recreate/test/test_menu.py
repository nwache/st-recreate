"""Differential tests for find_rect_at @ 0x171fe (src/menu.c).

The original takes C stack arguments (x.w, y.w, table.l) and returns the hit id in D0.w. It writes no
memory, so what is compared is its D0 low word against the candidate's return — on the game's own
main_menu_buttons table and on random tables poked into a scratch area, with points on, inside and
outside the inclusive, signed bounds.
"""
import ctypes
import random

import harness
from harness import differential, report
import emu

ENTRY = 0x171fe
MAIN_MENU_BUTTONS = 0x28eae
SCRATCH_TABLE = 0x60000                # clear of the program, the globals and the Malloc arena
ARGS = emu.STACK_TOP + 4               # first C argument, above the sentinel return address
ENTRY_BYTES = 10
WORD_MASK = 0xffff

harness._lib.find_rect_at.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_int16, ctypes.c_int16,
                                      ctypes.c_uint32]
harness._lib.find_rect_at.restype = ctypes.c_int16


def _word(value):
    return (value & WORD_MASK).to_bytes(2, "big")


def _table(entries, terminator=-1):
    """Encode [(id, x_min, x_max, y_min, y_max), ...] plus a terminator: ANY negative id ends the
    table (the original's `tst.w (a2) / bge`), not just -1."""
    return b"".join(b"".join(_word(v) for v in e) for e in entries) + _word(terminator)


def _check(x, y, table, pokes=None, label=""):
    args = {ARGS: _word(x) + _word(y) + table.to_bytes(4, "big")}
    diffs, info = differential(ENTRY, {"_pokes": {**(pokes or {}), **args}},
                               lambda lib, buf: lib.find_rect_at(buf, x, y, table))
    assert not diffs, f"{label}\n{report(diffs[:12])}"
    oracle = info["regs"]["d0"] & WORD_MASK
    assert oracle == info["ret"] & WORD_MASK, f"{label}: oracle {oracle:#x}, candidate {info['ret']:#x}"
    return oracle


def _menu_buttons():
    image = harness.make_image()
    entries, at = [], MAIN_MENU_BUTTONS
    while int.from_bytes(image[at:at + 2], "big", signed=True) >= 0:
        entries.append(tuple(int.from_bytes(image[at + k:at + k + 2], "big", signed=True) for k in range(0, 10, 2)))
        at += ENTRY_BYTES
    return entries


def test_main_menu_buttons_hit_and_miss():
    buttons = _menu_buttons()
    assert len(buttons) == 6, buttons                  # draw_main_menu draws six
    for ident, x0, x1, y0, y1 in buttons:
        for x, y in ((x0, y0), (x1, y1), ((x0 + x1) // 2, (y0 + y1) // 2)):
            assert _check(x, y, MAIN_MENU_BUTTONS, label=f"button {ident} at {x},{y}") == ident
        for x, y in ((x0 - 1, y0), (x1 + 1, y1), (x0, y0 - 1), (x1, y1 + 1)):
            _check(x, y, MAIN_MENU_BUTTONS, label=f"edge of button {ident} at {x},{y}")
    assert _check(0, 0, MAIN_MENU_BUTTONS, label="top-left corner") == WORD_MASK   # -1: no button


def test_empty_table_returns_none():
    assert _check(5, 5, SCRATCH_TABLE, {SCRATCH_TABLE: _word(-1)}, "empty table") == WORD_MASK


def test_fuzz_random_tables():
    rng = random.Random(1989)
    for case in range(300):
        entries = []
        for ident in range(rng.randint(1, 8)):
            x0, y0 = rng.randint(-400, 400), rng.randint(-300, 300)
            entries.append((rng.choice((ident, rng.randint(0, 0x7fff))), x0, x0 + rng.randint(-5, 120),
                            y0, y0 + rng.randint(-5, 80)))
        e = rng.choice(entries)
        x = rng.choice((e[1], e[2], rng.randint(-500, 500)))
        y = rng.choice((e[3], e[4], rng.randint(-400, 400)))
        terminator = rng.choice((-1, -2, -0x8000, -rng.randint(1, 0x8000)))
        # A rect AFTER the terminator that would match: reaching it means the walk did not stop. The
        # terminator is padded to a whole entry so such a walk lands on it aligned, and fails an
        # assertion instead of reading misaligned zeros off the end of the image.
        trailing = bytes(ENTRY_BYTES - 2) + _table([(0x1234, x, x, y, y)])
        _check(x, y, SCRATCH_TABLE, {SCRATCH_TABLE: _table(entries, terminator) + trailing},
               f"case {case}: ({x},{y}) in {entries}, terminator {terminator}")
