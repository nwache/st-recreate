"""The checks that keep catalog.py, names.txt, STATUS.md and src/ in step (the kit's batch/suite.py), run in make test.

The suite's per-function differential, the C as a host library against the original, is retired here (batch 128,
2026-12-07): the native C reads pinned globals (include/world_state.h) that a host library cannot share with the
original's image, so every function is verified on the target instead (atari/splice/test_splice.py)."""
import harness                                       # noqa: F401  binds the kit to this project
from recreate_kit.batch.suite import (               # noqa: F401  (pytest collects them from here)
    test_catalog_names_are_names_txt_names, test_every_catalog_function_has_cases,
    test_no_signed_offset_added_to_the_pointer_separately, test_status_catalog_section_is_current)
