"""Puts recreate/emblemes/ (the editor's catalog.py), recreate/test/ (the game's generator helpers: world.py) and the
kit on the path (its own test/ first), and binds the kit to EMBLEMES.TOS, as ../../test/conftest.py does to FULL.PRG."""
import sys
from pathlib import Path

EMBLEMES = Path(__file__).resolve().parents[1]
# its own test/ first: `import harness` is this one (binding EMBLEMES.TOS), not the game's beside world.py
sys.path[:0] = [str(EMBLEMES / "test"), str(EMBLEMES), str(EMBLEMES.parent / "test"), str(EMBLEMES.parents[3] / "tools")]

from recreate_kit import project                     # noqa: E402

project.load(EMBLEMES)

import harness                                       # noqa: E402,F401
