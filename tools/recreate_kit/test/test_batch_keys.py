"""project._batch: the [batch] table's keys checked one by one -- a bool key (case_cache) taken as a bool and nothing
else, an int key (functions_in_program) refusing a bool, as before the bool kind existed."""
import sys
import types
from pathlib import Path

import pytest

KIT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(KIT.parent))                              # tools/, for a run of this file alone
sys.modules.setdefault("catalog", types.ModuleType("catalog"))

from recreate_kit import project                                 # noqa: E402

REQUIRED = {"functions_in_program": 1, "spliced_program": "build/splice/GAME.PRG"}


def _batch(**extra):
    return project._batch({"batch": {**REQUIRED, **extra}}, Path("."))


def test_case_cache_is_off_unless_asked():
    assert _batch().case_cache is False


def test_case_cache_true_is_taken():
    assert _batch(case_cache=True).case_cache is True


@pytest.mark.parametrize("value", ["true", 1, 0])
def test_case_cache_refuses_what_is_not_a_bool(value):
    with pytest.raises(TypeError):
        _batch(case_cache=value)


def test_an_int_key_still_refuses_a_bool():
    with pytest.raises(TypeError):
        project._batch({"batch": {**REQUIRED, "functions_in_program": True}}, Path("."))
