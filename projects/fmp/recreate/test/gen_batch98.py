"""Case generators for batch 98: ask_robot_takeover, the hidden "ROBOT ?" question -- the front screen copied to the
back, the bar, the swap, then LAST_KEY's release and a new press; the J key hands the current player to the computer.

Batch 46's scene (batch 23's world, batch 39's board, the swap on batch 38's schedule). LAST_KEY holds J on entry, as
when human_turn_loop asks on that key, or now and then nothing (the release wait passes at once, so no store is
scheduled there, but the site is declared). The IKBD interrupt's stores are scheduled at the original's re-reads of LAST_KEY: the release after
a few polls, then the press -- J (yes) or another scancode (1 among them, which tells a byte poll from a word one).
Host only: the waits poll sites the splice moves.
"""
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch23 import _scene
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_misc import LAST_KEY
from world import word

ROBOT_KEY = 0x24
UP_WAIT, DOWN_WAIT = 0x1461a, 0x14622
TIMER_EVENT = 0x2ae34
OTHER_KEYS = (0x01, 0x39, 0x1c, 0x23, 0x25)


def _store(pc, shift, nth, value):
    return {"pc": pc + shift, "nth": nth, "addr": LAST_KEY + shift, "width": 1, "value": value}


@case("ask_robot_takeover", count=40, poison=False, max_insns=100_000_000)
def ask_robot_takeover(rng, shift):
    """half the presses J, the release and the press each after one to five polls"""
    for n in range(1 << 30):
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        held = ROBOT_KEY if rng.random() < 0.85 else 0
        press = ROBOT_KEY if n % 2 == 0 else rng.choice(OTHER_KEYS)
        pokes.update({LAST_KEY + shift: bytes([held]), TIMER_EVENT + shift: word(rng.choice((0, 0, 2)))})
        stores = [_store(UP_WAIT, shift, rng.randint(1, 5), 0)] if held else []
        stores.append(_store(DOWN_WAIT, shift, rng.randint(1, 5), press))
        _flip(rng, shift, pokes, schedule=stores)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {UP_WAIT + shift, DOWN_WAIT + shift})   # both always polled
        yield [], pokes
