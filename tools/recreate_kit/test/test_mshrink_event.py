"""Pin GEMDOS Mshrink's two OS events (os.h OS_EVENT_MSHRINK / OS_EVENT_MSHRINK_SIZE): the call is always granted
and changes nothing in the image, so without them a start-up's size arithmetic (FMP's crt0: the program's size from
its basepage) could be anything and still agree. kit_smoke_project's MSHRINK_ENTRY against kit_candidate.c's
g_mshrink; skips whole without the shared oracle or a C compiler."""
import ctypes

import pytest

from kit_smoke_project import MSHRINK_BLOCK, MSHRINK_ENTRY, MSHRINK_SIZE, bind

harness = bind()


def _mshrink(block, size):
    harness._lib.g_mshrink.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint32, ctypes.c_uint32]
    return harness.differential(MSHRINK_ENTRY, {}, lambda lib, buf: lib.g_mshrink(buf, block, size))


def test_the_oracle_logs_the_block_then_the_size():
    _, _, out = harness.emu.run(harness.make_image(), MSHRINK_ENTRY)
    assert out["events"] == [(harness.OS_EVENT_MSHRINK, MSHRINK_BLOCK), (harness.OS_EVENT_MSHRINK_SIZE, MSHRINK_SIZE)]


def test_a_candidate_making_the_same_call_agrees():
    diffs, _ = _mshrink(MSHRINK_BLOCK, MSHRINK_SIZE)
    assert not diffs


@pytest.mark.parametrize("block, size", [(MSHRINK_BLOCK, MSHRINK_SIZE + 2), (MSHRINK_BLOCK + 2, MSHRINK_SIZE)])
def test_a_wrong_block_or_size_is_a_mismatch(block, size):
    with pytest.raises(AssertionError, match="Mshrink"):
        _mshrink(block, size)
