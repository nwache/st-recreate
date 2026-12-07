"""Case generators for batch 46: handle_hotkeys.

Each case presses one key and predicts the original's path: its swaps (batch 38's FRCLOCK stores), the key's
release at the wait that path ends on, and for the pause key's easter egg the release, a new press and a last
release. Whether a pause shows the egg depends on random16, which the generator works out with random16's C
(verified since batch 6) on a scratch image of the case.
"""
import itertools
from pathlib import Path

import harness
import oracle_call
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch12 import _noise
from gen_batch16 import BANK
from gen_batch23 import _scene
from gen_batch31 import PAK_SCREEN_BUFFER
from gen_batch33 import LOADED_BANK, LOADED_BARGE_BANK, SHOT_BANK, SHOT_SPRITES, VIEW_ROW
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import STATUS_PANEL_SHOWN, _flip
from gen_batch39 import _board
from gen_batch40 import MAX_COL, MAX_ROW, MOUSE_X, PANEL_Y, TIMER_EVENT
from gen_batch43 import TIDE_KEY_UP_WAIT_PC
from gen_misc import LAST_KEY, MINIMAP, MOUSE_BUTTONS
from world import G, long, word

BIN = Path(__file__).resolve().parents[2] / "bin"
TIMER_RUNNING, RANDOM_STATE = 0x2ae22, 0x2a15a
PAK_BUFFER = 0xa0000
OWN_BANK_POINTERS = (LOADED_BARGE_BANK, SHOT_SPRITES)
VIEW_KEYS = (0x22, 0x23, 0x30, 0x31)
TOGGLES = {0x38: 0x14cfc, 0x3c: 0x14cea, 0x6e: 0x14cea}   # key: its release wait
SCORES_KEY, SCORES_WAIT = 0x13, 0x14dde
OVERVIEW_KEYS, OVERVIEW_WAIT = (0x40, 0x6c), 0x14cd6
LOOK_KEY, LOOK_WAIT = 0x44, 0x14d16
PAUSE_KEY, PAUSE_WAIT, EGG_UP_WAIT, EGG_DOWN_WAIT = 0x19, 0x14dcc, 0x14d98, 0x14da0


def _release(pc, shift, value=0):
    return {"pc": pc + shift, "nth": 1, "addr": LAST_KEY + shift, "width": 1, "value": value}


def _random16(pokes, shift):
    """the value random16 returns on this case's image (its low word, signed), from the original loaded at the case's
    shift: at the Ghidra addresses it read another random state, and a forecast egg-less pause took the egg"""
    value = oracle_call.result("random16", pokes=pokes, shift=shift) & 0xffff
    return value - 0x10000 if value & 0x8000 else value


@case("handle_hotkeys", count=120, poison=False, max_insns=800_000_000)
def handle_hotkeys(rng, shift):
    bounds = itertools.cycle([(key, row, col) for row, col in zip((0, 1, MAX_ROW - 1, MAX_ROW), (MAX_COL, MAX_COL - 1, 1, 0))
                              for key in VIEW_KEYS])
    presses = itertools.cycle((0x01, 0x39, 0x1c))   # the egg's new press (scancode 1 tells a byte poll from a word)
    while True:
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        for pointer in (0x2b110, 0x2b1bc, 0x2b122):  # draw_overview's banks, as batch 31
            pokes[pointer + shift] = pokes[0x2b108 + shift]
        col = rng.choice((0, 1, MAX_COL, rng.randrange(0, MAX_COL + 1)))   # the bounds and one inside them
        row = rng.choice((0, 1, MAX_ROW, rng.randrange(0, MAX_ROW + 1)))
        pokes.update({VIEW_ROW + shift: word(row) + word(col), MOUSE_BUTTONS + shift: b"\0", MINIMAP + shift: word(0),
                      TIMER_EVENT + shift: word(rng.choice((0, 2))), STATUS_PANEL_SHOWN + shift: word(1),
                      PANEL_Y + shift: word(rng.randrange(0, 60)) + word(rng.randrange(0, 200)),
                      MOUSE_X + shift: word(rng.randrange(0, 320)) + word(rng.randrange(0, 200)),
                      G["game_over"] + shift: word(rng.choice((0, 0, 1)))})
        key = rng.choice(VIEW_KEYS * 3 + tuple(TOGGLES) + (SCORES_KEY, LOOK_KEY, PAUSE_KEY, PAUSE_KEY, PAUSE_KEY, 0x39) + OVERVIEW_KEYS)
        pokes[LAST_KEY + shift] = bytes([key])
        stores, swaps, sites = [], 0, []
        if key in VIEW_KEYS:                     # each view key at every bound, and one step from it, in turn
            key, row, col = next(bounds)
            pokes[LAST_KEY + shift] = bytes([key])
            pokes[VIEW_ROW + shift] = word(row) + word(col)
        if key in TOGGLES:
            stores = [_release(TOGGLES[key], shift)]
        elif key == SCORES_KEY:
            stores, swaps = [_release(SCORES_WAIT, shift)], 1
        elif key in OVERVIEW_KEYS:               # one pass of the overview, ended by the timer (batch 43)
            pokes[TIMER_EVENT + shift] = word(2)
            stores, swaps = [_release(OVERVIEW_WAIT, shift)], 2
            sites = [SELECT_POLL_PC + shift, TIDE_KEY_UP_WAIT_PC + shift]
        elif key == LOOK_KEY:                    # the look ends on the key at once: two swaps
            stores, swaps = [_release(LOOK_WAIT, shift)], 2
        elif key == PAUSE_KEY:
            running = rng.choice((0, 1, 1))
            pokes[TIMER_RUNNING + shift] = word(running)
            egg = False
            if running:
                want_egg = rng.random() < 0.5
                for _ in range(200):             # a random16 state that gives (or does not give) the egg
                    pokes[RANDOM_STATE + shift] = word(rng.randrange(1 << 16)) + word(rng.randrange(1 << 16))
                    if (_random16(pokes, shift) % 10 == 0) == want_egg:
                        break
                egg = _random16(pokes, shift) % 10 == 0
            if egg:                              # the disk in, best.pak staged; release, a press, a release
                staged, _ = harness.stage_files([("toutspr.pak", _noise(rng, 16)), ("best.pak", (BIN / "BEST.PAK").read_bytes())])
                for bank in (SHOT_BANK, LOADED_BANK):    # batch 33's own banks sit where the harness stages files
                    pokes.pop(bank, None)
                for pointer in OWN_BANK_POINTERS:
                    pokes[pointer + shift] = long(BANK)
                pokes.update(staged)
                pokes.update({PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER), PAK_BUFFER: _noise(rng, 64)})
                stores = [_release(EGG_UP_WAIT, shift), _release(EGG_DOWN_WAIT, shift, next(presses)),
                          _release(PAUSE_WAIT, shift)]
                for store in stores:
                    store["nth"] = rng.choice((1, 1, 2, 3))
                swaps = 2
            else:
                stores = [_release(PAUSE_WAIT, shift)]
        for store in stores:
            store["nth"] = max(store["nth"], rng.choice((1, 1, 2, 4)) if store["pc"] != EGG_DOWN_WAIT + shift else store["nth"])
        _flip(rng, shift, pokes, swaps=swaps, schedule=stores)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | set(sites))
        yield [], pokes
