"""Project-local harness: binds the shared kit (tools/recreate_kit) to this game.

Everything below re-exports the kit's differential driver unchanged, so every
`from harness import differential, report` in test/ keeps working as before.
"""
import sys
from pathlib import Path

_KIT = Path(__file__).resolve().parents[4] / "tools"      # <repo>/tools
sys.path.insert(0, str(_KIT))

from recreate_kit import project                          # noqa: E402
project.load(Path(__file__).resolve().parents[1])         # the recreate/ dir

from recreate_kit.harness import *                        # noqa: E402,F401,F403
from recreate_kit.harness import _lib  # noqa: E402,F401  (tests set argtypes on it)
from recreate_kit import harness as _kit_harness          # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))   # recreate/: oracle_patches.py
import oracle_patches                                     # noqa: E402

# the oracle runs the original without its copy protection, as the reconstruction (oracle_patches.py)
_kit_harness.set_base_image(oracle_patches.apply(bytearray(_kit_harness.BASE_IMAGE)))
