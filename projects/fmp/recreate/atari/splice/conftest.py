"""The splice suite's collection, ordered for pytest-xdist's work stealing (the Makefile's --dist worksteal).

xdist hands each worker a contiguous block of the WHOLE collection at the start: test_splice.py's per-function items
and the tests around them (its lint and checks, test_pinned.py). Ordered here, over every item, the heaviest items
(test_splice.ITEM_ESTIMATES, from each case's measured cost) are dealt one per worker block (the kit's
progress.worksteal_order); the rest count as free. Ordered inside test_splice.py instead, the dozen other tests moved
the block boundaries, and the heaviest items queued at the ends of other workers' blocks.
"""
import math
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[5] / "tools"))
from recreate_kit.batch import progress  # noqa: E402


def pytest_collection_modifyitems(session, config, items):
    def estimate(item):
        callspec = getattr(item, "callspec", None)
        known = getattr(item.module, "ITEM_ESTIMATES", {})
        if callspec is None or callspec.id not in known:
            return 0.0                                     # a check, not a function's cases
        return math.inf if known[callspec.id] is None else known[callspec.id]   # never measured: first

    items[:] = progress.worksteal_order(sorted(items, key=lambda item: -estimate(item)), progress.xdist_workers())


def pytest_collection_finish(session):
    """FMP_CYCLE_PROFILE=DIR: every passing case's cycles, original and C, recorded there (cycle_profile.py, `make profile`).
    test_splice.py puts this folder on sys.path; a run that does not collect it has nothing to profile."""
    directory = os.environ.get("FMP_CYCLE_PROFILE")
    if directory and "test_splice" in sys.modules:
        import cycle_profile
        cycle_profile.install(directory)
