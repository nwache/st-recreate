"""Case generators for batch 45: the supervisor installers' vector and VBL-queue stores.

The VBL queue ($456 points at it) gets its free slot anywhere in the seven searched, or none (the original then
takes the seventh); the Timer C vector ($114) and its saved copy any longs.
"""
from recreate_kit.batch.cases import case
from world import long

VBLQUEUE, QUEUE, TIMER_C_VECTOR = 0x456, 0x56000, 0x114
MOUSE_VBL_SLOT, SAVED_TIMER_C_VECTOR = 0x2a264, 0x2b1a2
SEARCHED = 7


def _queue(rng):
    """eight slots: busy (a routine's address) or free, the first free one anywhere in the seven, or none"""
    slots = [rng.randrange(0x10000, 0x40000) & ~1 for _ in range(SEARCHED + 1)]
    free = rng.choice(list(range(SEARCHED)) + [None, None])
    if free is not None:
        slots[free] = 0
        for later in range(free + 1, SEARCHED + 1):   # later slots free or not
            slots[later] = rng.choice((0, slots[later]))
    return b"".join(long(s) for s in slots)


@case("install_mouse_vbl_sv", count=40)
def install_mouse_vbl_sv(rng, shift):
    while True:
        yield [], {VBLQUEUE: long(QUEUE), QUEUE: _queue(rng), MOUSE_VBL_SLOT + shift: long(rng.randrange(1 << 32))}


@case("remove_mouse_vbl_sv", count=20)
def remove_mouse_vbl_sv(rng, shift):
    while True:
        slot = QUEUE + 4 * rng.randrange(SEARCHED)
        yield [], {QUEUE: _queue(rng), MOUSE_VBL_SLOT + shift: long(slot)}


@case("install_timer_c_sv", count=10)
def install_timer_c_sv(rng, shift):
    while True:
        yield [], {TIMER_C_VECTOR: long(rng.randrange(1 << 24)), SAVED_TIMER_C_VECTOR + shift: long(rng.randrange(1 << 32))}


@case("remove_timer_c_sv", count=10)
def remove_timer_c_sv(rng, shift):
    while True:
        yield [], {TIMER_C_VECTOR: long(rng.randrange(1 << 24)), SAVED_TIMER_C_VECTOR + shift: long(rng.randrange(1 << 24))}
