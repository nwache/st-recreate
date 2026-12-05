"""Case generators for batch 104: the XBIOS floppy bindings Floprd, Flopwr and Flopfmt, which no code in the game calls
(it reads its disk through GEMDOS and its own FDC code), each to a call the kit has no model for -- the kit models no
sectors (disk.h's seam is file-level). Each case DECLARES the call (kit os.h, "DECLARED CALLS"): both sides log the call
and its frame's words and return the declared d0. What is verified is the frame and the d0 passed back.

The arguments over their range: a buffer, the unused filler long, drive 0/1, sector 1..9, track 0..79, side 0/1, a
count; Flopfmt's sectors per track, interleave, magic $87654321 and virgin word $E5E5 among random values. The declared
results random, the error codes among them.
"""
from recreate_kit.batch.cases import DECLARED_CALL, case

XBIOS = 14
CALLS = {"xbios_floprd": (8, 9), "xbios_flopwr": (9, 9), "xbios_flopfmt": (10, 12)}
RESULTS = (0, -1, -2, -11, -13, 0x7fffffff, -0x80000000)
MAGIC, VIRGIN = 0x87654321, 0xe5e5 - 0x10000


def _word(rng, typical):
    return rng.choice(typical + (0x7fff, -1, -0x8000, rng.randrange(-0x8000, 0x8000)))


def _long(rng):
    return rng.choice((0, 0x60000, 0xffffffff, rng.randrange(1 << 32)))


def _transfer(rng):
    return [_long(rng), _long(rng), _word(rng, (0, 1)), _word(rng, (1, 5, 9)), _word(rng, (0, 1, 40, 79)), _word(rng, (0, 1)),
            _word(rng, (1, 2, 9))]


def _format(rng):
    return [_long(rng), _long(rng), _word(rng, (0, 1)), _word(rng, (9, 10)), _word(rng, (0, 79)), _word(rng, (0, 1)),
            _word(rng, (1, 11)), rng.choice((MAGIC, rng.randrange(1 << 32))), _word(rng, (VIRGIN,))]


ARGS = {"xbios_floprd": _transfer, "xbios_flopwr": _transfer, "xbios_flopfmt": _format}


def _binding(name):
    function, words = CALLS[name]

    @case(name, count=30)
    def generator(rng, shift):
        while True:
            result = rng.choice(RESULTS + (rng.randrange(-(1 << 31), 1 << 31),))
            yield ARGS[name](rng), {DECLARED_CALL: {"trap": XBIOS, "function": function, "words": words, "result": result}}
    return generator


for _name in CALLS:
    _binding(_name)
