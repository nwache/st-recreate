"""Every reconstructed function: where it is, how the original is called, where its C lives.

The splice, the catalog suite (test/test_catalog.py) and the splice test all read it, so a function is added
in one place. The row's fields are the kit's: tools/recreate_kit/batch/schema.py.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from recreate_kit.batch.schema import ARG_BYTES, RESULT_MASK, VARARGS, Function  # noqa: E402,F401  (re-exported)


FUNCTIONS = (
)

BY_NAME = {f.name: f for f in FUNCTIONS}
