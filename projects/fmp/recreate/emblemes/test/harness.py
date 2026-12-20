"""The editor's harness: binds the shared kit (tools/recreate_kit) to EMBLEMES.TOS (../project.toml), as
../../test/harness.py does to FULL.PRG -- without FULL.PRG's oracle patches (its copy protection; the editor has none).
"""
import sys
from pathlib import Path

_KIT = Path(__file__).resolve().parents[5] / "tools"      # <repo>/tools
sys.path.insert(0, str(_KIT))

from recreate_kit import project                          # noqa: E402
project.load(Path(__file__).resolve().parents[1])         # recreate/emblemes/

from recreate_kit.harness import *                        # noqa: E402,F401,F403
from recreate_kit.harness import _lib  # noqa: E402,F401
