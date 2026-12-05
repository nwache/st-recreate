"""Differential tests for game_main's reaction to the copy-protection check (src/protection.c).

The slice is $10BCA..$10BF6: `tst.w -2(a5)` reads the check's low word back from game_main's frame,
then players 1..4's two buffer pointers are cleared when it is nonzero. The run starts at the `tst.w`
with the result already in the frame slot, and stops at $10BF6 where both paths rejoin. The pointer
arrays — slot 0 and the longwords either side included — are seeded with noise so a clear that is
missing, extra or one slot off is a byte difference, and `poison` proves each zero is the candidate's
own store.
"""
import ctypes
import random

import harness
from harness import differential, report

SLICE_START = 0x10bca
SLICE_END = 0x10bf6
A4 = 0x30e6e
FRAME = 0x60000                       # a5 for the slice: game_main's frame, clear of everything
RESULT_SLOT = FRAME - 2               # game_main's `-2(a5)`
PLAYER_BUFFER_378 = 0x2ac76
PLAYER_BUFFER_100 = 0x2ac8a
NOISE_FROM = PLAYER_BUFFER_378 - 8    # the two arrays and a margin either side
NOISE_TO = PLAYER_BUFFER_100 + 5 * 4 + 8

harness._lib.apply_copy_protection_result.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint16]
harness._lib.apply_copy_protection_result.restype = None


def _check(result, seed, poison=True):
    rng = random.Random(seed)
    pokes = {NOISE_FROM: bytes(rng.randrange(1, 256) for _ in range(NOISE_TO - NOISE_FROM)),
             RESULT_SLOT: result.to_bytes(2, "big")}
    diffs, info = differential(SLICE_START, {"a4": A4, "a5": FRAME, "_pokes": pokes},
                               lambda lib, buf: lib.apply_copy_protection_result(buf, result),
                               stop_pc=SLICE_END, poison=poison and result != 0)
    assert not diffs, f"result {result:#06x}\n{report(diffs[:12])}"
    return info["writes"]


def test_pass_touches_nothing():
    writes = _check(0, seed=1, poison=False)
    assert not any(NOISE_FROM <= a < NOISE_TO for a in writes), "a pass cleared a buffer pointer"


def test_failure_values():
    # the check's own failure word, and any other nonzero word (`tst.w`)
    for seed, result in enumerate((0x22b7, 0x0001, 0x8000, 0xffff, 0x0100)):
        writes = _check(result, seed)
        assert sum(1 for a in writes if NOISE_FROM <= a < NOISE_TO) == 2 * 4 * 4   # 2 arrays x 4 players x 4 bytes


def test_fuzz():
    rng = random.Random(2603)
    for seed in range(100):
        _check(rng.choice((0, rng.randrange(0x10000))), seed + 100)
