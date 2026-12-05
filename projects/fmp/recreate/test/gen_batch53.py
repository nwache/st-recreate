"""Case generators for batch 53: gprintf's number directives' entries, the argument read through GPRINTF_ARGS."""
from recreate_kit.batch.cases import case
from gen_batch18 import FONT, SCREEN
from gen_batch52 import _font_state, _x
from world import long, word

GPRINTF_ARGS, ARGS = 0x272a6, 0x50100
NUL_QUOTIENT = 0x100 - ord('0')               # a first digit whose byte wraps to 0


def _number_case(name, is_long, digits):
    @case(name, count=80, poison=False)   # the pass would invert GPRINTF_ARGS, a wild pointer on the host
    def generator(rng, shift):
        """values of every width the digits hold -- 0, one digit, all digits -- and past them (a quotient past 9)"""
        while True:
            top = 10 ** digits
            nul_first = NUL_QUOTIENT * top // 10 + rng.randrange(top // 10)   # '0' + 208 wraps to NUL: the string ends at once
            value = rng.choice((0, rng.randrange(10), rng.randrange(top), top - 1, rng.randrange(top, top * 7), nul_first,
                                rng.randrange(1 << (32 if is_long else 16))))
            value &= 0xffffffff if is_long else 0xffff
            pokes = _font_state(rng, shift)
            pokes[ARGS] = (long(value) if is_long else word(value)) + word(rng.randrange(1 << 16))
            pokes[GPRINTF_ARGS + shift] = long(ARGS)
            yield [SCREEN, FONT, rng.choice((_x(rng), rng.randrange(250, 320))), rng.randrange(0, 192)], pokes
    return generator


_number_case("gprintf_word3", False, 3)
_number_case("gprintf_word5", False, 5)
_number_case("gprintf_long6", True, 6)
