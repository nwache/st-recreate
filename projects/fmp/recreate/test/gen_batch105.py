"""Case generators for batch 105: set_trap6_vector, BIOS Setexc(0x26, keyboard_remap) -- the keyboard layout flag
parked in the unused TRAP #6 vector for EMBLEMES.TOS, the old vector back.

Batch 85's scene (Setexc's model: the old vector back, the new one stored) with the vector's slot holding a random
long, and the remap flag 0 or 1 as the game toggles it (and now and then any byte).
"""
from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from world import long

TRAP6_SLOT = 0x26 * 4
KEYBOARD_REMAP = 0x2a18e


@case("set_trap6_vector", count=20)
def set_trap6_vector(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        pokes.update({TRAP6_SLOT: long(rng.randrange(1 << 32)), KEYBOARD_REMAP + shift: bytes([rng.choice((0, 1, rng.randrange(256)))])})
        yield [], pokes
