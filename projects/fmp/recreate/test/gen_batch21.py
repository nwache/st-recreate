"""Case generators for batch 21: gprintf."""
from recreate_kit.batch.cases import case
from gen_batch19 import _screen
from gen_batch18 import SCREEN

FORMAT, STRINGS = 0x50000, 0x50400
LITERALS = b"ABCxyz 019:-+.\x01\x1f\x7f\xe9"


def _format(rng):
    """(format bytes, varargs words): random literals and directives, each directive's argument in the words."""
    fmt, words, strings = bytearray(), [], 0
    for _ in range(rng.randrange(0, 10)):
        kind = rng.choice("LLLodlsCFINDP%?")
        if kind == "L":
            fmt += bytes((rng.choice(LITERALS),))
        elif kind in "od":
            fmt += b"%" + kind.encode()
            words.append(rng.choice((0, 1, 9, 10, 99, 100, 999, 1000, rng.randrange(0x10000))))
        elif kind == "l":
            value = rng.choice((0, 7, 99999, 100000, 999999, 1000000, rng.randrange(1 << 32)))
            fmt += b"%l"
            words += [value >> 16, value & 0xffff]
        elif kind == "s":
            address = STRINGS + 0x40 * strings
            strings += 1
            fmt += b"%s"
            words += [address >> 16, address & 0xffff]
        elif kind in "CF":
            fmt += b"%" + kind.encode() + bytes((rng.choice(b"0123456789:ABCDEFabz!"),))
        elif kind == "P":
            fmt += b"%%"
        elif kind == "?":
            fmt += b"%" + bytes((rng.choice(b"qZ \x01\0"),))     # % then NUL: drawn, and the walk goes on past it
        else:
            fmt += b"%" + kind.encode()
    return bytes(fmt) + b"\0", words, strings


@case("gprintf", count=200, max_insns=2_000_000)
def gprintf(rng, shift):
    while True:
        fmt, words, strings = _format(rng)
        pokes = _screen(rng, shift)
        pokes[FORMAT] = fmt
        for n in range(strings):
            pokes[STRINGS + 0x40 * n] = bytes(rng.choice(LITERALS) for _ in range(rng.randrange(0, 8))) + b"\0"
        x = rng.choice((rng.randrange(0, 200), rng.randrange(-20, 0)))
        yield [x, rng.choice((rng.randrange(0, 190), rng.randrange(-8, 0))), SCREEN, FORMAT, words], pokes
