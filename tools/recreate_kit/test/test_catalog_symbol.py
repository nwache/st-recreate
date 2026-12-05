"""Pin catalog Function.symbol: the C entry point a case binds when the original's name cannot be a C function's
(`main`, `_start`), while `name` stays the names.txt one the suite and STATUS use. A bind that ignored it would look
up `main` in the candidate .so: a missing symbol, or worse a different function of that name.

Needs no bound project: `cases` imports a project's catalog, so a stand-in module is registered (as
test_parallel_batch.py does)."""
import sys
import types
from pathlib import Path

KIT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(KIT.parent))
sys.modules.setdefault("catalog", types.ModuleType("catalog"))

from recreate_kit.batch import cases, mutate           # noqa: E402
from recreate_kit.batch.schema import Function         # noqa: E402


class _Entry:
    """a ctypes function's settable signature"""
    argtypes = restype = None


def _lib(*symbols):
    return types.SimpleNamespace(**{symbol: _Entry() for symbol in symbols})


def test_a_row_without_a_symbol_binds_its_name():
    lib = _lib("draw")
    assert cases.bind(lib, Function("draw", 0x10000, ("w",), "a.c")) is lib.draw


def test_a_row_with_a_symbol_binds_that_c_function():
    lib = _lib("main", "fmp_main")
    assert cases.bind(lib, Function("main", 0x1013a, (), "game.c", symbol="fmp_main")) is lib.fmp_main


def test_mutate_selects_a_symbol_rows_cases_by_its_catalog_name():
    """--functions names C definitions; the suite's test ids are catalog names"""
    rows = [Function("main", 0x1013a, (), "game.c", symbol="fmp_main"), Function("draw", 0x10000, (), "game.c")]
    assert mutate.catalog_names(rows, ["fmp_main", "draw"]) == ["main", "draw"]
    assert mutate.catalog_names(rows, ["main"]) == []
