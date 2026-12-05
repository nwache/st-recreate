"""Case generators for batch 107: the IKBD driver's supervisor routines -- the two installs (the IKBD reset, or mode
0's joystick reporting and mouse keycodes; then ikbd_vbl in the VBL queue's first free slot, the ACIA vector at $118
saved and acia_interrupt put in it, the driver marked in) and the removal (ikbd_vbl's slot cleared, the vector put
back, the reset command, the driver marked out).

The VBL queue (TOS's vblqueue at $456 points to it) is eight slots in scratch memory: other routines' addresses, with
the free slot (the installs) or ikbd_vbl (the removal) at each position in turn, or nowhere -- then the eighth slot is
the one written. The ACIA vector, the saved vector and the flag are random; the ACIA status declared with TDRE set,
as batch 106's cases do.
"""
from recreate_kit.batch.cases import HW_SEED, case
from world import long

VBL_QUEUE, QUEUE, SLOTS = 0x456, 0x70000, 8
ACIA_VECTOR, SAVED_ACIA_VECTOR, IKBD_INSTALLED = 0x118, 0x2a186, 0x2a190
IKBD_VBL = 0x267b4
ACIA_STATUS, TX_RDY = 0xfffc00, 0x02


def _other(rng, special):
    """another routine's address: anything but the slot value the routine looks for"""
    while True:
        address = rng.randrange(0x10000, 0x30000) & ~1
        if address != special:
            return address


def _queue(rng, special, at):
    """eight slots of other routines' addresses, `special` at slot `at` (or nowhere when `at` is None)"""
    slots = [_other(rng, special) for _ in range(SLOTS)]
    if at is not None:
        slots[at] = special
    return b"".join(long(s) for s in slots)


def _scene(rng, shift, special, n):
    at = n % (SLOTS + 1)                         # each slot in turn, then none
    return {VBL_QUEUE: long(QUEUE), QUEUE: _queue(rng, special, at if at < SLOTS else None),
            ACIA_VECTOR: long(rng.randrange(1 << 32)), SAVED_ACIA_VECTOR + shift: long(rng.randrange(1 << 32)),
            IKBD_INSTALLED + shift: bytes([rng.choice((0, 0xff, rng.randrange(256)))]),
            HW_SEED: {ACIA_STATUS: rng.randrange(256) | TX_RDY}}


def _install(name):
    @case(name, count=18)
    def generator(rng, shift):
        for n in range(1 << 30):
            yield [], _scene(rng, shift, 0, n)
    return generator


_install("ikbd_reset_install_sv")
_install("ikbd_mode0_install_sv")


@case("ikbd_remove_sv", count=18)
def ikbd_remove_sv(rng, shift):
    for n in range(1 << 30):
        yield [], _scene(rng, shift, IKBD_VBL + shift, n)
