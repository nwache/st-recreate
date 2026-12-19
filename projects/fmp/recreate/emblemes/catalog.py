"""The emblem editor's reconstructed functions (EMBLEMES.TOS): where each is, how the original calls it, where its C
lives. The same table as ../catalog.py's for FULL.PRG, read the same ways: atari/splice/splice.py builds the spliced
EMBLEMES.TOS from it when FMP_SPLICE_TARGET=emblemes (atari/splice/target.py puts this directory first on the path),
and atari/splice/test_splice.py runs each row's cases (test/gen_*.py here) on it and on the original.

The C is in ../src/ beside the game's; the library routines the editor shares with FULL.PRG are the game's C, spliced
along (STATUS.md, "The emblem editor in FULL.PRG": step 1 found them the same routines).
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "tools"))
from recreate_kit.batch.schema import ARG_BYTES, RESULT_MASK, VARARGS, Function  # noqa: E402,F401  (re-exported)


FUNCTIONS = (
    # undo
    Function("save_undo", 0x10906, (), "emblem.c", native=True),
    Function("restore_undo", 0x10924, (), "emblem.c", native=True),
    # the zoomed grid
    Function("draw_grid_cell", 0x10942, ("w", "w", "w"), "emblem.c", native=True),
)

BY_NAME = {f.name: f for f in FUNCTIONS}
