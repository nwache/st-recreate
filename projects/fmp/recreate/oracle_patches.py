"""What the tests change in the original before running it as the oracle: the copy protection, which the
reconstruction does not have.

game_main ($10A6E) Supexec's copy_protection_check_sv at $10BB4 and, on a copy of the disk, clears the computer
players' buffer pointers ($10BCA..$10BF6). The reconstruction leaves the whole slice out (removed 2026-12-06: no
new original floppies will be made, and the C runs from any disk). So that game_main stays verified against the
original, the original's slice is skipped too: its first instruction becomes a `bra.b` to $10BF6, where both of the
check's paths join. The Supexec, the floppy reads and the reaction never run, in the oracle as in the C.

Applied to every load of the original the tests make: the differential's base image (test/harness.py) and
test_splice.py's original. The bytes replaced are checked first, so a different FULL.PRG fails loudly.
"""

GHIDRA_TEXT = 0x10000                               # names.txt addresses are TEXT offsets + this

PROTECTION_CALL = 0x10bb4                           # game_main: `pea copy_protection_check_sv`, the slice's start
PROTECTION_JOIN = 0x10bf6                           # ...and where the pass and the failure meet again
PEA_ABS_L = bytes.fromhex("4879")                   # the opcode word the patch replaces
BRA_B = 0x60                                        # bra.b: the displacement is from the instruction's end
BRA_B_BYTES = 2

# {Ghidra address: (the original's bytes, the bytes the oracle runs)}
PATCHES = {
    PROTECTION_CALL: (PEA_ABS_L, bytes([BRA_B, PROTECTION_JOIN - (PROTECTION_CALL + BRA_B_BYTES)])),
}


def apply(image, base=GHIDRA_TEXT):
    """the patches written into `image` (a bytearray holding the original loaded at `base`), in place; refuses an
    image whose bytes there are not the original's"""
    for address, (original, patched) in PATCHES.items():
        at = address - GHIDRA_TEXT + base
        found = bytes(image[at:at + len(original)])
        if found != original:
            raise ValueError(f"oracle patch at ${address:X}: expected {original.hex()}, found {found.hex()} -- "
                             f"not the reference FULL.PRG")
        image[at:at + len(patched)] = patched
    return image
