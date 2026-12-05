"""Case generators for batch 56: Supexec and its callers (on batch 45's vector and VBL-queue state).

The oracle runs a Supexec'd routine nested; the C calls the routine's C. The original's XBIOS stub parks
registers in project.toml's trap_save_bands, which the comparison leaves out.
"""
from recreate_kit.batch.cases import case
from gen_batch45 import MOUSE_VBL_SLOT, QUEUE, SAVED_TIMER_C_VECTOR, SEARCHED, TIMER_C_VECTOR, VBLQUEUE, _queue
from world import long, word

MOUSE_X = 0x2a1ac
ROUTINES = (0x19600, 0x19616, 0x26c18, 0x26c32)     # install / remove timer C, install / remove the mouse VBL


def _state(rng, shift):
    slot = QUEUE + 4 * rng.randrange(SEARCHED)
    return {TIMER_C_VECTOR: long(rng.randrange(1 << 24)), SAVED_TIMER_C_VECTOR + shift: long(rng.randrange(1 << 24)),
            VBLQUEUE: long(QUEUE), QUEUE: _queue(rng), MOUSE_VBL_SLOT + shift: long(slot),
            MOUSE_X + shift: word(rng.randrange(320)) + word(rng.randrange(200))}


@case("xbios_supexec", count=40)
def xbios_supexec(rng, shift):
    while True:
        yield [rng.choice(ROUTINES) + shift], _state(rng, shift)


for _name in ("install_timer_c", "remove_timer_c", "init_mouse_cursor", "remove_mouse_cursor"):
    case(_name, count=20)(lambda rng, shift: ([[], _state(rng, shift)] for _ in iter(int, 1)))
