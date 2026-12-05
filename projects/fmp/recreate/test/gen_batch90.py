"""Case generators for batch 90: the Timer C handler, run as an interrupt (catalog `irq`), and the per-second blink of
the turn marker it calls while the computer plays.

timer_c_handler chains to the vector it replaced with `move.l saved,-(a7); rts`; each case points that vector at the
program's own bare `rte` (TIMER_A_IDLE_IRQ, $24B00), so the chain ends the interrupt and the run. A case puts the turn
timer on or off, the tick count just short of or at a second, the computer's view up or not (with the skip key down
now and then), the clock's digits at their borrow edges, and the countdown about to run out.
"""
from recreate_kit.batch.cases import case
from gen_batch12 import _noise
from gen_batch15 import SCREEN, _window
from gen_batch23 import _scene
from gen_misc import LAST_KEY
from world import long, word

SCREEN_FRONT, SCREEN_BACK = 0x2ab48, 0x2ab70
TIMER_C_COUNT, SAVED_TIMER_C_VECTOR, IDLE_RTE = 0x2ab44, 0x2b1a2, 0x24b00
TIMER_RUNNING, TIMER_TICKS, TIMER_SECONDS = 0x2ae22, 0x2ae24, 0x2ae26
TIMER_MINUTES, TIMER_TENS, TURN_COUNTDOWN, TIMER_EVENT = 0x2ae2a, 0x2ae2c, 0x2ae30, 0x2ae34
COMPUTER_VIEW_SHOWN, SKIP_REQUESTED, BLINK_PHASE = 0x2abf4, 0x2abf6, 0x2bac4
SKIP_KEY = 0x1f


def _blink_scene(rng, shift):
    _, pokes = _scene(rng, shift)
    pokes.update({SCREEN_FRONT + shift: long(SCREEN), SCREEN: _noise(rng, 32000 + 320),
                  SCREEN_BACK + shift: long(rng.randrange(1 << 32)), **_window(rng, shift),
                  BLINK_PHASE + shift: word(rng.choice((0, 1, 0x100, 0x101, rng.randrange(1 << 16))))})
    return pokes


@case("blink_turn_marker", count=30)
def blink_turn_marker(rng, shift):
    while True:
        yield [], _blink_scene(rng, shift)


@case("timer_c_handler", count=80)
def timer_c_handler(rng, shift):
    while True:
        pokes = _blink_scene(rng, shift)
        pokes.update({TIMER_C_COUNT + shift: long(rng.randrange(1 << 32)), SAVED_TIMER_C_VECTOR + shift: long(IDLE_RTE + shift),
                      TIMER_RUNNING + shift: word(rng.choice((0, 1, 1, 1))),
                      TIMER_TICKS + shift: word(rng.choice((199, 199, 0, 150, 200, 0xffff))),
                      TIMER_SECONDS + shift: word(rng.choice((0, 0, 1, 5, 9))),   # 1: down to 0, no borrow
                      TIMER_MINUTES + shift: word(rng.choice((0, 0, 1, 3))) + word(rng.choice((0, 0, 1, 3, 5))),   # minutes, tens
                      TURN_COUNTDOWN + shift: long(rng.choice((1, 1, 2, 1000, 0))),
                      TIMER_EVENT + shift: word(rng.choice((0, 1))),
                      COMPUTER_VIEW_SHOWN + shift: word(rng.choice((0, 1, 1))) + word(rng.choice((0, 1))),   # ...and SKIP_REQUESTED
                      LAST_KEY + shift: bytes([rng.choice((0, SKIP_KEY, SKIP_KEY, 0x39))])})
        yield [], pokes
