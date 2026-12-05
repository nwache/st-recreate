"""Case generators for batch 72: tide_forecast_screen over batch 61's board scene.

Its waits are poll_select_input loops (batch 37's scheduled-write model at SELECT_POLL_PC): a press after a few idle
polls (left, or right, which opens the shutter in 33 frames), a release, a second press; or the turn timer's event
already set, which ends each wait at its first poll. Each swap gets its VBL store (batch 38). Host only.
"""
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch9 import _cursor
from gen_batch12 import _noise
from gen_batch16 import BANK
from gen_batch22 import TIDE_SCHEDULE
from gen_batch31 import PAK_SCREEN_BUFFER
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import FRONT, SCREEN_FRONT, _flip
from gen_batch39 import SHUTTER_SPRITES
from gen_batch61 import _board
from gen_batch62 import _set
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import FLAGS, G, LAYER, OWNER, RECORD, TYPE, UNIT_TABLE, UNITS, long, word

PAK_BUFFER = 0xa8000
TIMER_EVENT = 0x2ae34
SHUTTER_FRAMES = 33
LAST_TURN = 25
FREE, STUCK = 0x02, 0x01


def _press(shift, nth, value):
    return {"pc": SELECT_POLL_PC + shift, "nth": nth, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": value}


@case("tide_forecast_screen", count=12, poison=False, max_insns=400_000_000)
def tide_forecast_screen(rng, shift):
    """weather layers or none, before the last turn or at it; the timer's event or a press, left or right"""
    while True:
        pokes = _board(rng, shift)
        pokes.update(_cursor(rng, shift))
        player = pokes[G["current_player"] + shift][1]
        if rng.random() < 0.8:                        # a weather layer of the player's
            unit = rng.randrange(1, UNITS)
            _set(pokes, unit, TYPE, [LAYER])
            _set(pokes, unit, OWNER, [player])
            _set(pokes, unit, FLAGS, [FREE])
        turn = rng.choice((rng.randrange(1, LAST_TURN), rng.randrange(1, LAST_TURN), LAST_TURN))
        timer = rng.random() < 0.25
        pokes.update({SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000), PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER),
                      SHUTTER_SPRITES + shift: long(BANK), G["turn_number"] + shift: word(turn),
                      TIDE_SCHEDULE + shift: bytes(rng.choice((0, 1, 2, 3)) for _ in range(26)),
                      TIMER_EVENT + shift: word(2 if timer else 0), MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
        right = rng.random() < 0.5
        first = 1 + rng.choice((0, 1, 3))
        released = first + 1 + rng.choice((0, 1))
        second = released + 1 + rng.choice((0, 2))
        presses = [] if timer else [_press(shift, first, 2 if right else 1), _press(shift, released, 0),
                                    _press(shift, second, 1)]
        table = pokes[UNIT_TABLE]
        layers = sum(1 for n in range(1, UNITS) if table[n * RECORD + TYPE] == LAYER and table[n * RECORD + OWNER] == player
                     and not table[n * RECORD + FLAGS] & STUCK)
        if layers and turn < LAST_TURN:
            opened = SHUTTER_FRAMES if right and not timer else 0
            _flip(rng, shift, pokes, swaps=1 + opened + 1 + 1, schedule=presses)   # closed, opening, open; the board
            pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {SELECT_POLL_PC + shift})   # polled with nothing due too
        else:
            _flip(rng, shift, pokes, swaps=1)         # no forecast: the board redrawn only
        yield [], pokes
