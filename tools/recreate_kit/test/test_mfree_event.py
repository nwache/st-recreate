"""Pin GEMDOS Mfree's OS event (os.h OS_EVENT_MFREE): the call is always granted and changes nothing in the image, so
without it a free skipped, or of the wrong block, would agree (FMP batch 133: unload_music's free, gone under a mutant).
kit_smoke_project's MFREE_ENTRY against kit_candidate.c's g_mfree; skips whole without the shared oracle or a C
compiler."""
import ctypes

import pytest

from kit_smoke_project import MFREE_BLOCK, MFREE_ENTRY, bind

harness = bind()


def _mfree(block):
    harness._lib.g_mfree.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint32]
    return harness.differential(MFREE_ENTRY, {}, lambda lib, buf: lib.g_mfree(buf, block))


def test_the_oracle_logs_the_block():
    _, _, out = harness.emu.run(harness.make_image(), MFREE_ENTRY)
    assert out["events"] == [(harness.OS_EVENT_MFREE, MFREE_BLOCK)]


def test_a_candidate_making_the_same_call_agrees():
    diffs, _ = _mfree(MFREE_BLOCK)
    assert not diffs


def test_a_wrong_block_is_a_mismatch():
    with pytest.raises(AssertionError, match="Mfree"):
        _mfree(MFREE_BLOCK + 2)


def test_a_skipped_free_is_a_mismatch():
    with pytest.raises(AssertionError, match="Mfree"):
        harness.differential(MFREE_ENTRY, {}, lambda lib, buf: None)
