"""Case generators for batch 85: BIOS Setexc (the kit's new model, os.h os_setexc) and what the program builds on it:
the swap trap's install and removal, and the screens set up and freed around them.

Setexc's numbers are drawn from slots the model serves -- trap #5's (the program's own), other trap and interrupt
vectors, and system vectors past the table -- never the four trap vectors the oracle borrows (refused there, so a
case would be void). The vector is a random long or -1 (an inquiry, which stores nothing). The prior contents of
every slot touched are random, as are the saved vector and the screens' block.
"""
from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from world import long, word

SAVED_TRAP5_VECTOR, SCREEN_BACK_BLOCK = 0x2a260, 0x2bb4c
SCREEN_FRONT, SCREEN_BACK = 0x2ab48, 0x2ab70
CLIP_BOX = 0x2a6e0                                # y min, y max, x min, x max: four words
TRAP5 = 0x25
SERVED_NUMBERS = (0x25, 0x25, 0x23, 0x28, 0x45, 0x46, 0x4d, 0x102)   # trap #3/#5/#8, MFP vectors, etv_timer
INQUIRE = 0xffffffff


def _vector_slot(rng, number):
    return {number * 4: long(rng.randrange(1 << 32))}


@case("bios_setexc", count=40)
def bios_setexc(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        number = rng.choice(SERVED_NUMBERS)
        pokes.update(_vector_slot(rng, number))
        yield [number, rng.choice((INQUIRE, rng.randrange(1 << 32)))], pokes


@case("install_swap_trap", count=20)
def install_swap_trap(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        pokes.update({**_vector_slot(rng, TRAP5), SAVED_TRAP5_VECTOR + shift: long(rng.randrange(1 << 32))})
        yield [], pokes


@case("remove_swap_trap", count=20)
def remove_swap_trap(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        pokes.update({**_vector_slot(rng, TRAP5), SAVED_TRAP5_VECTOR + shift: long(rng.choice((INQUIRE, rng.randrange(1 << 32))))})
        yield [], pokes


@case("init_screens", count=20)
def init_screens(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        pokes.update({**_vector_slot(rng, TRAP5), SAVED_TRAP5_VECTOR + shift: long(rng.randrange(1 << 32)),
                      SCREEN_BACK_BLOCK + shift: long(rng.randrange(1 << 32)),
                      SCREEN_FRONT + shift: long(rng.randrange(1 << 32)), SCREEN_BACK + shift: long(rng.randrange(1 << 32)),
                      CLIP_BOX + shift: b"".join(word(rng.randrange(1 << 16)) for _ in range(4))})
        yield [], pokes


@case("free_screens", count=20)
def free_screens(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        pokes.update({**_vector_slot(rng, TRAP5), SAVED_TRAP5_VECTOR + shift: long(rng.randrange(1 << 32)),
                      SCREEN_BACK_BLOCK + shift: long(rng.randrange(1 << 32))})
        yield [], pokes
