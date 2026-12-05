"""Case generators for batch 102: the GEMDOS bindings no code in the game calls -- Fattrib, Fdup, Fforce, Frename --
each to a call the kit has no model for, so each case DECLARES the call (kit os.h, "DECLARED CALLS"): both sides log
it and the words of its frame and return the declared d0. What is verified is the binding's frame (its arguments, in
the order it pushes them; Frename's third word the low byte of its argument, zero-extended) and the d0 it passes back.

The arguments are random over their whole range (a name pointer, handles either side of the standard 0..5, a flag and
an attribute), the declared results too, negative error codes among them.
"""
from recreate_kit.batch.cases import DECLARED_CALL, case

GEMDOS = 1
CALLS = {"gemdos_fattrib": (0x43, 4), "gemdos_fdup": (0x45, 1), "gemdos_fforce": (0x46, 2), "gemdos_frename": (0x56, 4)}
RESULTS = (0, 1, 6, 0x21, -1, -33, -36, 0x7fffffff, -0x80000000)


def _word(rng):
    return rng.choice((0, 1, 5, 6, 0x7fff, -1, -0x8000, rng.randrange(-0x8000, 0x8000)))


def _long(rng):
    return rng.choice((0, 0x60000, 0xffffffff, rng.randrange(1 << 32)))


ARGS = {"gemdos_fattrib": lambda rng: [_long(rng), rng.choice((0, 1, _word(rng))), _word(rng)],
        "gemdos_fdup": lambda rng: [_word(rng)],
        "gemdos_fforce": lambda rng: [_word(rng), _word(rng)],
        "gemdos_frename": lambda rng: [rng.choice((0, _word(rng))), _long(rng), _word(rng)]}


def _binding(name):
    function, words = CALLS[name]

    @case(name, count=30)
    def generator(rng, shift):
        while True:
            result = rng.choice(RESULTS + (rng.randrange(-(1 << 31), 1 << 31),))
            yield ARGS[name](rng), {DECLARED_CALL: {"trap": GEMDOS, "function": function, "words": words, "result": result}}
    return generator


for _name in CALLS:
    _binding(_name)
