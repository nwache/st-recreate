"""Pin ``hatari_headless.signature_window``: which fixup-free run of TEXT a loaded program is found by.

Synthetic programs, so each expectation is arithmetic. The three windows are tried in order — before
the first fixup, after the last TEXT fixup, the widest gap between two — and the guarded regressions
are a DATA fixup leaking into the "after the last" arithmetic (it made that run negative and refused
Full Metal Planète's FULL.PRG), and an earlier window being displaced by a later one.
"""
import struct
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hatari_headless as hh                          # noqa: E402
import prg_relayout                                   # noqa: E402

TEXT_LEN = 0x40
DATA_LEN = 0x10


def _prg(fixups, text_len=TEXT_LEN, data_len=DATA_LEN):
    body = bytes((i * 7 + 3) & 0xff for i in range(text_len + data_len))
    header = struct.pack(hh.PRG_HEADER_FORMAT, hh.PRG_MAGIC, text_len, data_len, 0, 0, 0, 0, 0)
    return header + body + prg_relayout.encode_reloc_table(sorted(fixups))


def _text(image):
    return image[hh.PRG_HEADER_BYTES:hh.PRG_HEADER_BYTES + TEXT_LEN]


def test_run_before_the_first_fixup_is_preferred():
    image = _prg([0x20, 0x30])
    assert hh.signature_window(image) == (0, _text(image)[:0x20])


def test_run_after_the_last_text_fixup_ignores_data_fixups():
    image = _prg([0x2, 0x10, TEXT_LEN + 4])            # a DATA fixup past the end of TEXT
    assert hh.signature_window(image) == (0x14, _text(image)[0x14:])


def test_widest_gap_between_fixups_is_the_last_resort():
    # gaps: 0x06..0x08 (2), 0x0c..0x1c (0x10), 0x20..0x24 (4), 0x28..0x3c (0x14); the last fixup ends TEXT
    image = _prg([0x2, 0x8, 0x1c, 0x24, TEXT_LEN - 4, TEXT_LEN + 4])
    assert hh.signature_window(image) == (0x28, _text(image)[0x28:0x3c])


def test_no_window_long_enough_is_refused():
    with pytest.raises(SystemExit):
        hh.signature_window(_prg(list(range(0x2, TEXT_LEN, 8))))
