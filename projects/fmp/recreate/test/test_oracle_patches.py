"""The oracle's patch (oracle_patches.py): the original's copy protection skipped, as the reconstruction leaves it out.

A patch at the wrong place would still pass its own byte check if that place happened to open with the same opcode
word, so the branch is decoded here: it must be a bra.b from the protection's call to the join of its two paths.
"""
import pytest

import harness
import oracle_patches as patches

BRA_B_DISPLACEMENT_FROM = 2               # a branch's displacement counts from the instruction's end


def _branch_target(image, address):
    opcode, displacement = image[address], image[address + 1]
    assert opcode == patches.BRA_B, f"${address:X} holds {opcode:#04x}, not bra.b"
    return address + BRA_B_DISPLACEMENT_FROM + (displacement - 0x100 if displacement & 0x80 else displacement)


def test_the_differential_runs_the_patched_original():
    image = harness.make_image()
    assert _branch_target(image, patches.PROTECTION_CALL) == patches.PROTECTION_JOIN


def test_the_patch_lands_on_the_join_at_any_load_base():
    shift = 0x4000
    image = bytearray(len(harness.BASE_IMAGE) + shift)
    image[shift:] = harness.BASE_IMAGE                  # the loaded original moved up: the bra.b is PC-relative
    patches.apply(image, patches.GHIDRA_TEXT + shift)
    assert _branch_target(image, patches.PROTECTION_CALL + shift) == patches.PROTECTION_JOIN + shift


def test_an_image_that_is_not_the_original_is_refused():
    image = bytearray(harness.make_image())             # already patched: the pea is gone
    with pytest.raises(ValueError, match="not the reference FULL.PRG"):
        patches.apply(image)
