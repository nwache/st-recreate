"""A catalog row's `regs`: which arguments go in registers, and which stay on the stack (a None entry).

FMP's human_turn takes a pushed word and hands its callee the caller's d4 / d5 untouched, so its C takes all
three and the test seeds the two registers and pushes the word. A wrong split is quiet: the word lands in a
register nobody reads, and the run still compares a routine started on a zero argument.

Needs no bound project or build: `cases` imports the project's catalog, so a stand-in module is registered.
"""
import sys
import types
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))      # tools/, for a run of this file alone
# cases.py imports the project's catalog. The stand-in stays in sys.modules for the session: a later kit test that
# binds a project and imports its catalog must import it before this module is collected, or drop this entry.
sys.modules.setdefault("catalog", types.ModuleType("catalog"))

from recreate_kit.batch import cases                             # noqa: E402
from recreate_kit.batch.schema import Function                   # noqa: E402


def _row(args, regs):
    return Function("probe", 0x10000, args, "probe.c", regs=regs)


def test_every_argument_in_a_register_pushes_nothing():
    regs, stacked = cases.register_glue(_row(("l", "l"), ("d0", "d1")), (0x12345678, -1))
    assert regs == {"d0": 0x12345678, "d1": 0xffffffff} and stacked == b""


def test_a_none_entry_stays_on_the_stack_in_order():
    regs, stacked = cases.register_glue(_row(("w", "w", "l", "w"), (None, "d4", None, "d5")), (-2, 7, 0xa0b0c0d0, 9))
    assert regs == {"d4": 7, "d5": 9}
    assert stacked == bytes.fromhex("fffe" "a0b0c0d0")      # the word, then the long: the stacked ones in order


def test_a_short_regs_list_is_refused():
    with pytest.raises(ValueError, match="regs names 1 registers for 2 arguments"):
        cases.register_glue(_row(("w", "w"), ("d4",)), (1, 2))


@pytest.mark.parametrize("regs", [("", "d4"), ("d4", "d4")])
def test_an_empty_or_repeated_register_is_refused(regs):
    """either would drop an argument silently: in no register and not pushed, or overwritten by the next"""
    with pytest.raises(ValueError, match="distinct register name"):
        cases.register_glue(_row(("w", "w"), regs), (1, 2))


@pytest.mark.parametrize("regs", [("d0", None), ("d0", "d1")])
def test_varargs_are_refused_even_stacked(regs):
    """a stacked rest_at would be placed by c_arguments past the register arguments too"""
    with pytest.raises(ValueError, match="varargs"):
        cases.register_glue(_row(("l", "rest_at"), regs), (1, [1, 2]))
