"""Case generators for src/menu.c (test/cases.py protocol).

find_rect_at walks a table of (id, x_min, x_max, y_min, y_max) words, inclusive and signed, ended by ANY negative id (the
original's `tst.w (a2) / bge`). First the game's own main_menu_buttons: each button's corners and centre, a point just
off each edge, the top-left corner (no button); then an empty table; then the main menu at random points, and random
tables with random terminators (formerly the hand-written battery test_menu.py's cases).
"""
import harness
from recreate_kit.batch.cases import case

MAIN_MENU_BUTTONS = 0x28eae          # inside the program: moves with `shift`
MENU_BUTTONS = 6                     # draw_main_menu draws six
SCRATCH_TABLE = 0x60000              # clear of the program, the globals and the Malloc arena
ENTRY_BYTES = 10
EMPTY_TABLE_POINT = (5, 5)
EARLY_TABLES = 6                     # random tables among the first cases


def _word(value):
    return (value & 0xffff).to_bytes(2, "big")


def _table(entries, terminator=-1):
    return b"".join(b"".join(_word(v) for v in e) for e in entries) + _word(terminator)


def _menu_buttons():
    """the main menu's table as the program holds it (at the Ghidra addresses)"""
    image = harness.make_image()
    entries, at = [], MAIN_MENU_BUTTONS
    while int.from_bytes(image[at:at + 2], "big", signed=True) >= 0:
        entries.append(tuple(int.from_bytes(image[at + k:at + k + 2], "big", signed=True) for k in range(0, ENTRY_BYTES, 2)))
        at += ENTRY_BYTES
    assert len(entries) == MENU_BUTTONS, entries
    return entries


def _random_table(rng):
    """random rects, a point on or near one, a random terminator, and after it a rect that would match: reaching it
    means the walk did not stop (the terminator padded to a whole entry, so such a walk lands on it aligned)"""
    entries = []
    for ident in range(rng.randint(1, 8)):
        x0, y0 = rng.randint(-400, 400), rng.randint(-300, 300)
        entries.append((rng.choice((ident, rng.randint(0, 0x7fff))), x0, x0 + rng.randint(-5, 120), y0, y0 + rng.randint(-5, 80)))
    chosen = rng.choice(entries)
    x = rng.choice((chosen[1], chosen[2], rng.randint(-500, 500)))
    y = rng.choice((chosen[3], chosen[4], rng.randint(-400, 400)))
    terminator = rng.choice((-1, -2, -0x8000, -rng.randint(1, 0x8000)))
    trailing = bytes(ENTRY_BYTES - 2) + _table([(0x1234, x, x, y, y)])
    return x, y, _table(entries, terminator) + trailing


@case("find_rect_at", count=120, poison=False)
def find_rect_at(rng, shift):
    """every kind of case inside the splice test's share (its first SPLICE_CASES, 40): the top-left corner (no button),
    the empty table, EARLY_TABLES random tables, then per button its centre (a hit) and a point just left of it (a
    miss); after those, the buttons' other corners and edges, then random points and tables"""
    yield [0, 0, MAIN_MENU_BUTTONS + shift], {}
    yield [*EMPTY_TABLE_POINT, SCRATCH_TABLE], {SCRATCH_TABLE: _word(-1)}
    for _ in range(EARLY_TABLES):
        x, y, table = _random_table(rng)
        yield [x, y, SCRATCH_TABLE], {SCRATCH_TABLE: table}
    buttons = _menu_buttons()
    first = [point for _, x0, x1, y0, y1 in buttons for point in (((x0 + x1) // 2, (y0 + y1) // 2), (x0 - 1, y0))]
    rest = [point for _, x0, x1, y0, y1 in buttons
            for point in ((x0, y0), (x1, y1), (x1 + 1, y1), (x0, y0 - 1), (x1, y1 + 1))]
    for x, y in first + rest:
        yield [x, y, MAIN_MENU_BUTTONS + shift], {}
    while True:
        if rng.random() < 0.5:
            yield [rng.randrange(-50, 400), rng.randrange(-50, 300), MAIN_MENU_BUTTONS + shift], {}
        else:
            x, y, table = _random_table(rng)
            yield [x, y, SCRATCH_TABLE], {SCRATCH_TABLE: table}
