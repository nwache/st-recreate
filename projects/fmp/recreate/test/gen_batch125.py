"""Case generators for batch 125: the start-up -- crt0 and _start (the header's jmp to it).

crt0 reads the basepage TOS pushed (its text, data and BSS lengths), moves the stack past them by CRT0_STACK_BYTES,
shrinks the TPA to that (Mshrink, whose block and size the kit logs), sets a4 and calls main. A case stops at main's
entry (its own stop, cases.STOP). The basepage holds FULL.PRG's own lengths, or now and then others, and sits where
the stack crt0 moves to lands in the stack's scratch band at the image's top (the oracle's pushes there are not
compared, and the C has no machine stack). Host only.
"""
import struct
from pathlib import Path

import emu  # noqa: F401  (harness first: binds the kit)
import harness
from recreate_kit.batch.cases import STOP, case
from gen_batch23 import _scene
from world import long

BIN = Path(__file__).resolve().parents[2] / "bin"
MAIN_PC = 0x1013a
TEXT_LEN, DATA_LEN, BSS_LEN = 0x0c, 0x14, 0x1c       # the basepage's section lengths
CRT0_STACK_BYTES = 0x2100
BASEPAGE_BYTES = 0x100
PRG_LENGTHS = struct.unpack(">III", (BIN / "FULL.PRG").read_bytes()[2:14])   # the header's text, data, BSS


def _start_up(rng, shift):
    _, pokes = _scene(rng, shift)
    lengths = PRG_LENGTHS if rng.random() < 0.6 else tuple(rng.randrange(0, 0x10000) for _ in range(3))
    size = sum(lengths) + CRT0_STACK_BYTES
    new_sp = harness.emu.STACK_TOP - 2 * rng.randrange(0x20, harness.emu.STACK_SCRATCH // 4)   # in the scratch band
    basepage = new_sp - size + rng.choice((0, 1))     # an odd end is rounded down to even
    page = bytearray(rng.randrange(256) for _ in range(BASEPAGE_BYTES))
    for offset, length in zip((TEXT_LEN, DATA_LEN, BSS_LEN), lengths):
        page[offset:offset + 4] = long(length)
    pokes.update({basepage: bytes(page), STOP: MAIN_PC + shift})
    return [basepage], pokes


@case("crt0", count=8, poison=False, max_insns=1_000_000)
def crt0(rng, shift):
    while not shift:
        yield _start_up(rng, shift)


@case("_start", count=4, poison=False, max_insns=1_000_000)
def start(rng, shift):
    while not shift:
        yield _start_up(rng, shift)
