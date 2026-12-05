"""Case generators for batch 43: overview_screen.

Every poll of poll_select_input (SELECT_POLL_PC) and the tide key's release are scheduled-write waits, and each
swap moves FRCLOCK (batch 38), so a case predicts the original's path exactly: one pass of its loop, ended by Esc,
the leave choice or the turn timer, after a hotkey, a right click (a choice on the legend or the minimap), a left
click (a preview held for a few frames) or nothing. The button, once its choice is made, is released at the next
poll that waits for it; a path that polls no more schedules no release (a store never reached voids a case).
"""
from pathlib import Path

from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from gen_batch33 import VIEW_ROW
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch40 import MAX_COL, MAX_ROW, MOUSE_X, TIMER_EVENT
from gen_misc import LAST_KEY, MINIMAP, MOUSE_BUTTONS, TIDE
from world import word

BIN = Path(__file__).resolve().parents[2] / "bin"
TIDE_KEY_UP_WAIT_PC, TIDE_KEY = 0x1bab4, 0x72
VIEW_STATES = 0x2ae38                        # A..F, six words
LOW_WATER, HIGH_WATER = 0x2b1d4, 0x2b1d6
LEGEND_RECTS = 0x294b0
HOTKEYS = {0x01: 18, 0x4a: 3, 0x4e: 18, 0x67: 0, 0x68: 1, 0x69: 2, 0x6a: 12, 0x6b: 13, 0x6c: 16, 0x6d: 7, 0x6e: 6, 0x6f: 8,
           0x70: 11, 0x71: 10}
ALWAYS_REDRAW = set(range(0, 4)) | set(range(6, 14)) | {16, 19}
PREVIEWS = set(range(6, 14)) | {16}   # a left click previews a kind or the zones


def _legend():
    """the overview's hit rects, read from the program: (id, x0, x1, y0, y1)"""
    data, rects = (BIN / "FULL.PRG").read_bytes()[28 + LEGEND_RECTS - 0x10000:], []
    while True:
        entry = [int.from_bytes(data[2 * k:2 * k + 2], "big", signed=True) for k in range(5)]
        if entry[0] < 0:
            return rects
        rects.append(entry)
        data = data[10:]


RECTS = _legend()


def _redraws(choice, low, high):
    """whether a right click's choice asks for a redraw (and so the tail's wait for the button's release)"""
    return choice in ALWAYS_REDRAW or (choice == 14 and not low) or (choice == 15 and not high)


@case("overview_screen", count=80, poison=False, max_insns=800_000_000)
def overview_screen(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        for pointer in (0x2b110, 0x2b1bc, 0x2b122):  # draw_overview's banks, as batch 31
            pokes[pointer + shift] = pokes[0x2b108 + shift]
        pokes[VIEW_ROW + shift] = word(rng.randrange(0, MAX_ROW + 1)) + word(rng.randrange(0, MAX_COL + 1))
        low, high = rng.choice(((0, 0), (0, 0), (1, 0), (0, 1)))
        pokes.update({TIDE + shift: word(rng.choice((0, 1, 2))), MINIMAP + shift: word(2 if high else 1 if low else 0),
                      LOW_WATER + shift: word(low), HIGH_WATER + shift: word(high),
                      VIEW_STATES + shift: b"".join(word(rng.choice((0, 1, rng.randrange(1 << 16)))) for _ in range(6)),
                      TIMER_EVENT + shift: word(2), LAST_KEY + shift: b"\0", MOUSE_BUTTONS + shift: b"\0"})
        scenario = rng.choice(("key", "key", "right", "right", "left", "left", "none"))
        stores, swaps = [], 2                    # the first frame and the pass's
        if scenario == "key":
            key = rng.choice(list(HOTKEYS) + [TIDE_KEY, TIDE_KEY])
            pokes[LAST_KEY + shift] = bytes([key])
            if key == TIDE_KEY:                  # released after a few polls; then the two polls of an idle pass
                stores.append({"pc": TIDE_KEY_UP_WAIT_PC + shift, "nth": rng.choice((1, 1, 2, 4)), "addr": LAST_KEY + shift,
                               "width": 1, "value": 0})
        elif scenario in ("right", "left"):
            rect = rng.choice(RECTS + [None])    # on a rect, or off them all
            if rect:
                x, y = rng.randint(rect[1], rect[2]), rng.randint(rect[3], rect[4])
            else:
                x, y = rng.randrange(152, 176), rng.randrange(0, 60)
            pokes[MOUSE_X + shift] = word(x) + word(y)
            choice = rect[0] if rect else -1
            idle = rng.choice((0, 0, 1, 3))
            if scenario == "right":
                pokes[MOUSE_BUTTONS + shift] = b"\2"
                if choice == 18 or _redraws(choice, low, high):   # its release, polled for after the first poll
                    stores.append({"pc": SELECT_POLL_PC + shift, "nth": 2 + idle, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0})
            else:
                pokes[MOUSE_BUTTONS + shift] = b"\1"
                if choice in PREVIEWS:           # the preview's frames, one swap each, until the release
                    stores.append({"pc": SELECT_POLL_PC + shift, "nth": 3 + idle, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0})
                    swaps += idle + 1
        _flip(rng, shift, pokes, swaps=swaps, schedule=stores)
        pokes["wait_sites"] = sorted(set(pokes["wait_sites"]) | {SELECT_POLL_PC + shift, TIDE_KEY_UP_WAIT_PC + shift})
        yield [], pokes
