"""The catalog row: where a reconstructed function is, how the original is called, where its C lives.

One table (the project's catalog.py) for three consumers, so a function is added in one place: the splice
builds the spliced program from it, suite.py runs each function's generated cases through the differential
harness, and the project's splice test runs the same cases on the spliced program and the original.

`args` is the original's stack layout, in order: 'w' a word (2 bytes, passed to the C as int16_t), 'l' a
long (4 bytes, uint32_t), 'rest' the address of the remaining varargs words (const uint16_t *), 'rest_at'
their image address instead. `result` is what the original returns in D0 and the test compares: 'w', 'l' or
None (void, or a value no caller reads). `returns_zero`: the original leaves d0 = 0 where the C returns
nothing. `regs` names the registers a register-glue routine takes its arguments in, in `args` order (e.g.
("d0", "d1")): the test puts them there instead of on the stack; the C still takes ordinary parameters. A None
entry leaves its argument on the stack (the stacked ones in order), e.g. (None, "d4", "d5").
`symbol` is the C function's name where the original's cannot be one (`main`, `_start`: a hosted toolchain
reserves them); the cases bind it, `name` stays the names.txt one.
`outs` names the further registers a register-glue routine leaves results in: the C takes a trailing
`uint32_t *out` and fills one word per register, compared in full after the run. `splice` False keeps a
function out of the spliced program (e.g. a caller reads a register the C does not preserve) while it stays
verified on the host.
`native` marks C that takes no `image`: its pointer arguments are real addresses (plain C data, the relocatable
build), so only a target suite can run it -- the host suite (suite.py) leaves it out, and the project's stub calls it
without the image argument.
"""
from dataclasses import dataclass


@dataclass(frozen=True)
class Function:
    name: str
    entry: int
    args: tuple
    source: str
    result: str = None
    returns_zero: bool = False
    splice: bool = True
    regs: tuple = ()
    outs: tuple = ()
    stop: int = 0          # a never-returning function's checkpoint PC: the original's run is diffed when it gets there
    irq: bool = False      # an interrupt handler: entered through an exception frame, so its `rte` ends the run
    native: bool = False   # no `image` parameter: pointers are real addresses (see above); target suites only
    symbol: str = None     # the C function's name when it cannot be the original's: `main` and `_start` are names a
                           # hosted toolchain reserves (gcc's -Wmain, crt1's entry); `name` stays the names.txt one


RESULT_MASK = {None: 0, "w": 0xffff, "l": 0xffffffff}
ARG_BYTES = {"w": 2, "l": 4}
# Varargs words: "rest" hands the C a pointer to them, "rest_at" their address in the image (where the original
# has them, above its fixed arguments), for a core that walks them through `image` and stores the pointer
VARARGS = ("rest", "rest_at")
