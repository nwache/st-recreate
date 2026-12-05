"""Case generators for batch 103: the XBIOS bindings Initmous and Xbtimer, which no code in the game calls, each to a
call the kit has no model for: each case DECLARES the call (kit os.h, "DECLARED CALLS"), and both sides log the call
and its frame's words and return the declared d0. What is verified is the frame (the arguments in the order the binding
pushes them) and the d0 passed back.

The arguments over their range: Initmous's type 0..4 and beyond, its parameter block and vector pointers; Xbtimer's
timer 0..3 and beyond, its control and data words, its vector. The declared results random, negative ones among them.
"""
from recreate_kit.batch.cases import DECLARED_CALL, case

XBIOS = 14
CALLS = {"xbios_initmous": (0, 5), "xbios_xbtimer": (0x1f, 5)}
RESULTS = (0, 1, -1, 0x7fffffff, -0x80000000)


def _word(rng, low=()):
    return rng.choice(low + (0x7fff, -1, -0x8000, rng.randrange(-0x8000, 0x8000)))


def _long(rng):
    return rng.choice((0, 0x60000, 0xffffffff, rng.randrange(1 << 32)))


ARGS = {"xbios_initmous": lambda rng: [_word(rng, (0, 1, 2, 3, 4)), _long(rng), _long(rng)],
        "xbios_xbtimer": lambda rng: [_word(rng, (0, 1, 2, 3)), _word(rng, (0, 1, 7)), _word(rng, (0, 1, 0xff)), _long(rng)]}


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
