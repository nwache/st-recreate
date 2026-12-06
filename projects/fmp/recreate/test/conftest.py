"""Puts recreate/ (catalog.py, shared with atari/splice/) and the kit on the path, and binds the kit to this
project, so a generator may import recreate_kit.batch.cases before or after harness."""
import sys
from pathlib import Path

RECREATE = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(RECREATE), str(RECREATE.parents[2] / "tools")]

from recreate_kit import project                     # noqa: E402

project.load(RECREATE)

import harness                                       # noqa: E402,F401  (installs the oracle's patched base image first)
