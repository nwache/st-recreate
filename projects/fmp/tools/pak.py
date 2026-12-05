#!/usr/bin/env python3
"""Full Metal Planète .PAK decoder: decompress, split the container, preview DEGAS screens.

Usage
-----
    python3 pak.py FILE.PAK [FILE.PAK ...] -o OUT_DIR [--png]

Writes, for each input, OUT_DIR/<NAME>.bin (the whole unpacked payload) and OUT_DIR/<NAME>_<NN>.bin
for every container entry; with --png, also OUT_DIR/<NAME>_<NN>.png for each full-screen DEGAS entry
(needs Pillow).

Where the format comes from (FULL.PRG, Ghidra addresses, see ../names.txt)
------------------------------------------------------------------------
`load_pak_resource` @ $2657E appends ".PAK" to a name, reads the file header, allocates
`unpacked + 8` bytes, reads the packed stream into the END of that buffer and calls
`decompress_pak_data` @ $27682 to unpack it in place (the screen back buffer holds its tables).
It then turns the container's offsets into pointers for the caller.

File:        u32 packed_size (= file size - 8), u32 unpacked_size, packed stream     (big-endian)
Stream:      blocks, each  u8 entry_count, u8 more_blocks (0/1), u16 stream_len  (LITTLE-endian)
               entry_count == 0: stream_len raw bytes
               otherwise:        symbol[n], left[n], right[n], then stream_len coded bytes
Payload:     u16 count, u32 offset[count] (from payload start), then the entries (big-endian)

A coded block is byte-pair encoding with byte reuse: dictionary entry i (1-based, in file order)
says "byte symbol[i] stands for the pair left[i], right[i]". A byte of the coded stream expands
through the LATEST entry for it, or is a literal when none exists. A child byte inside entry i
expands through the latest entry for it that is OLDER than i, so a byte value can be redefined.

A full-screen entry is a DEGAS .PI1 (32066 bytes): resolution word, 16 palette words, 32000 bytes
of low-res pixels, 32-byte colour-cycle block. `show_pak_screen` @ $118A8 reads the palette at
payload +8 and the pixels at +0x28, i.e. entry 0 at offset 6 plus 2 and plus 34.

Decoder first worked out from the 68000 routine in ../decompress_pak.py; this is the same
algorithm stated in terms of the format, pinned byte-for-byte against it on all 13 game files.
"""
import argparse
import bisect
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "tools"))

FILE_HEADER = ">II"                 # packed_size, unpacked_size
FILE_HEADER_LEN = struct.calcsize(FILE_HEADER)
BLOCK_HEADER = "<BBH"               # entry_count, more_blocks, stream_len — note little-endian
BLOCK_HEADER_LEN = struct.calcsize(BLOCK_HEADER)
DICT_TABLES = 3                     # symbol[], left[], right[]
COUNT_LEN = 2                       # payload: u16 entry count ...
OFFSET_LEN = 4                      # ... then u32 offsets

DEGAS_PI1_LEN = 2 + 32 + 32000 + 32
DEGAS_LOW_RES = 0
DEGAS_PALETTE_AT = 2
DEGAS_PIXELS_AT = 34
SCREEN_WIDTH, SCREEN_ROWS = 320, 200
PNG_SCALE = 2


def _expand_block(symbols, left, right, coded):
    """Decode one dictionary block (see the module docstring for the rule)."""
    entries_of = {}                                   # byte value -> its entry indices, ascending
    for index, symbol in enumerate(symbols, start=1):
        entries_of.setdefault(symbol, []).append(index)

    def entry_for(byte, older_than):
        """Index of the latest entry for `byte` below `older_than`, or 0 for a literal."""
        indices = entries_of.get(byte, ())
        pos = bisect.bisect_left(indices, older_than)
        return indices[pos - 1] if pos else 0

    no_limit = len(symbols) + 1
    out = bytearray()
    for code in coded:
        pending = [(code, no_limit)]                  # (byte to expand, entry it belongs to)
        while pending:
            byte, owner = pending.pop()
            entry = entry_for(byte, owner)
            if entry == 0:
                out.append(byte)
            else:                                     # right pushed first so left comes out first
                pending.append((right[entry - 1], entry))
                pending.append((left[entry - 1], entry))
    return out


def decompress(data):
    """Unpacked payload of a whole .PAK file. Raises ValueError on a malformed file."""
    if len(data) < FILE_HEADER_LEN:
        raise ValueError("file too small for a PAK header")
    packed_size, unpacked_size = struct.unpack_from(FILE_HEADER, data)
    if packed_size != len(data) - FILE_HEADER_LEN:
        raise ValueError("header packed size %d, file holds %d" % (packed_size, len(data) - FILE_HEADER_LEN))

    pos, out = FILE_HEADER_LEN, bytearray()
    while True:
        if pos + BLOCK_HEADER_LEN > len(data):
            raise ValueError("truncated block header at 0x%x" % pos)
        entry_count, more_blocks, stream_len = struct.unpack_from(BLOCK_HEADER, data, pos)
        pos += BLOCK_HEADER_LEN
        if more_blocks not in (0, 1):
            raise ValueError("block at 0x%x: continuation byte %d" % (pos - BLOCK_HEADER_LEN, more_blocks))
        tables_len = entry_count * DICT_TABLES
        if pos + tables_len + stream_len > len(data):
            raise ValueError("block at 0x%x runs past the end of the file" % (pos - BLOCK_HEADER_LEN))
        if entry_count == 0:
            out += data[pos:pos + stream_len]
        else:
            symbols = data[pos:pos + entry_count]
            left = data[pos + entry_count:pos + 2 * entry_count]
            right = data[pos + 2 * entry_count:pos + tables_len]
            out += _expand_block(symbols, left, right, data[pos + tables_len:pos + tables_len + stream_len])
        pos += tables_len + stream_len
        if not more_blocks:
            break

    if pos != len(data):
        raise ValueError("%d trailing bytes after the last block" % (len(data) - pos))
    if len(out) != unpacked_size:
        raise ValueError("unpacked %d bytes, header says %d" % (len(out), unpacked_size))
    return bytes(out)


def split_entries(payload):
    """The container's entries, in order. Each runs to the next entry's offset (the last to the end)."""
    (count,) = struct.unpack_from(">H", payload)
    table_end = COUNT_LEN + OFFSET_LEN * count
    offsets = list(struct.unpack_from(">%dI" % count, payload, COUNT_LEN))
    if any(not table_end <= o <= len(payload) for o in offsets) or offsets != sorted(offsets):
        raise ValueError("container offsets out of order or out of range")
    return [payload[start:end] for start, end in zip(offsets, offsets[1:] + [len(payload)])]


def is_degas_screen(entry):
    return len(entry) == DEGAS_PI1_LEN and struct.unpack_from(">H", entry)[0] == DEGAS_LOW_RES


def degas_png(entry, path):
    import st_pixels
    rows = st_pixels.decode_planar(entry, SCREEN_WIDTH, SCREEN_ROWS, offset=DEGAS_PIXELS_AT)
    image = st_pixels.to_rgb_image(rows, st_pixels.read_palette(entry, DEGAS_PALETTE_AT))
    st_pixels.scaled(image, PNG_SCALE).save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("paks", nargs="+", type=Path)
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("--png", action="store_true", help="render full-screen DEGAS entries")
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    failed = False
    for pak in args.paks:
        try:
            payload = decompress(pak.read_bytes())
            entries = split_entries(payload)
        except ValueError as error:
            print("%s: %s" % (pak.name, error), file=sys.stderr)
            failed = True
            continue
        stem = pak.stem.upper()
        (args.out / (stem + ".bin")).write_bytes(payload)
        screens = 0
        for n, entry in enumerate(entries):
            (args.out / ("%s_%02d.bin" % (stem, n))).write_bytes(entry)
            if args.png and is_degas_screen(entry):
                degas_png(entry, args.out / ("%s_%02d.png" % (stem, n)))
                screens += 1
        print("%-12s %7d bytes, %2d entries%s" % (pak.name, len(payload), len(entries),
                                                  ", %d DEGAS screen(s)" % screens if screens else ""))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
