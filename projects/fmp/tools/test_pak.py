"""Pin ``pak.py``: the PAK block format, the byte-pair rule with byte reuse, and the container split.

Synthetic files keep every expectation arithmetic. The guarded regressions: a child expanded through
its LATEST entry instead of the latest one older than its owner (a redefined byte decodes wrong
while every file whose dictionary never reuses a byte stays green), a big-endian block length, a
dropped continuation block, and a container entry cut at the wrong offset. The real-data check runs
only where the game files are present (they are not distributed).
"""
import struct
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pak                                            # noqa: E402

BIN = Path(__file__).resolve().parents[1] / "bin"


def _block(payload_or_tables, coded=b"", more=False):
    """A raw block (bytes) or a dictionary block ((symbols, left, right), coded)."""
    if isinstance(payload_or_tables, bytes):
        return struct.pack("<BBH", 0, int(more), len(payload_or_tables)) + payload_or_tables
    symbols, left, right = payload_or_tables
    return struct.pack("<BBH", len(symbols), int(more), len(coded)) + bytes(symbols) + bytes(left) + bytes(right) + coded


def _pak(*blocks, unpacked):
    body = b"".join(blocks)
    return struct.pack(">II", len(body), unpacked) + body


def test_raw_block_is_copied():
    assert pak.decompress(_pak(_block(b"HELLO"), unpacked=5)) == b"HELLO"


def test_pairs_expand_recursively_and_unknown_bytes_are_literals():
    # entry 1: 0x80 -> "AB"; entry 2: 0x81 -> 0x80 0x80
    block = _block(([0x80, 0x81], [0x41, 0x80], [0x42, 0x80]), bytes([0x81, 0x43, 0x80]))
    assert pak.decompress(_pak(block, unpacked=7)) == b"ABABCAB"


def test_a_redefined_byte_expands_through_the_entry_older_than_its_owner():
    # entry 1: 'A' -> "BC"; entry 2: 0x80 -> "AA" (each child 'A' = entry 1); entry 3: 'A' -> "DE".
    # At top level 'A' is entry 3; inside entry 2 it is still entry 1.
    block = _block(([0x41, 0x80, 0x41], [0x42, 0x41, 0x44], [0x43, 0x41, 0x45]), bytes([0x80, 0x41]))
    assert pak.decompress(_pak(block, unpacked=6)) == b"BCBCDE"


def test_block_length_is_little_endian_and_blocks_chain():
    first = _block(b"x" * 0x102, more=True)           # 0x0102 would read as 0x0201 big-endian
    second = _block(([0x80], [0x79], [0x7a]), bytes([0x80]))
    assert pak.decompress(_pak(first, second, unpacked=0x104)) == b"x" * 0x102 + b"yz"


def test_size_mismatches_are_rejected():
    good = _pak(_block(b"abc"), unpacked=3)
    with pytest.raises(ValueError):
        pak.decompress(good[:-1])                     # packed size no longer matches the file
    with pytest.raises(ValueError):
        pak.decompress(_pak(_block(b"abc"), unpacked=4))


def test_container_entries_run_to_the_next_offset():
    header_len = 2 + 4 * 2
    payload = struct.pack(">HII", 2, header_len, header_len + 3) + b"abc" + b"defg"
    assert pak.split_entries(payload) == [b"abc", b"defg"]


def test_container_rejects_offsets_inside_its_own_table():
    with pytest.raises(ValueError):
        pak.split_entries(struct.pack(">HI", 1, 2) + b"zz")


def test_real_paks_decode_to_their_declared_size_and_split():
    paks = sorted(BIN.glob("*.PAK"))
    if not paks:
        pytest.skip("game files not present in projects/fmp/bin")
    for path in paks:
        data = path.read_bytes()
        payload = pak.decompress(data)                # raises on any size mismatch
        assert len(payload) == struct.unpack_from(">I", data, 4)[0]
        assert sum(len(e) for e in pak.split_entries(payload)) <= len(payload)
    screen = pak.split_entries(pak.decompress((BIN / "ECRAN1.PAK").read_bytes()))[0]
    assert pak.is_degas_screen(screen)
