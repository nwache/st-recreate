"""Case generators for batch 48: the 32-bit arithmetic glue, its arguments in d0 and d1 (catalog `regs`).

Operands from the whole range and its edges -- 0, 1, 0xffff / 0x10000 (udivmod32's two paths), the signed extremes
-- and never a zero divisor, which traps on the 68000 (divu).
"""
from recreate_kit.batch.cases import case

EDGES = (0, 1, 2, 0xffff, 0x10000, 0x10001, 0x7fffffff, 0x80000000, 0x80000001, 0xffffffff, 0xfffffffe)


def _operand(rng):
    return rng.choice((rng.choice(EDGES), rng.randrange(1 << 32), rng.randrange(1 << 16), rng.randrange(1 << 20),
                       (-rng.randrange(1 << 16)) & 0xffffffff))


def _pairs(rng, divisor):
    for a in EDGES:                              # every pair of edges first, then random operands
        for b in EDGES:
            if b or not divisor:
                yield [a, b], {}
    while True:
        b = _operand(rng)
        if divisor and not b:
            continue
        yield [_operand(rng), b], {}


for _name, _divides in (("lmul32", False), ("udivmod32", True), ("udiv32", True), ("umod32", True), ("ldiv_signed", True),
                        ("lmod_signed", True)):
    case(_name, count=len(EDGES) ** 2 + 300)(lambda rng, shift, divides=_divides: _pairs(rng, divides))
