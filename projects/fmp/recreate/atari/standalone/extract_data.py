#!/usr/bin/env python3
"""Write the program's own data as assembler source, once, from the original FULL.PRG: data.S and shadowed.txt.

    python3 atari/standalone/extract_data.py            # rewrites atari/standalone/data.S and shadowed.txt
    python3 atari/standalone/extract_data.py --check    # exit 1 if either differs from what it would write

The standalone build (standalone.py) compiles the C and links it with these two committed files; it never reads
the original. They hold what is not code and cannot be derived from the C:

  * data.S -- the data the C uses, byte for byte, each block in its own section `.fmp.data.<address>` that the
    standalone link places at its original address. The candidates are the blocks of the original's TEXT that
    Ghidra's listing marks "not code" (strings, the font, the graphics and sound tables) and the DATA
    segment. A block is kept from the lowest address anything refers to:
    an address the compiled C holds (a relocation against fmp_ghidra_zero in the splice's link, which compiles the
    same C), or a pointer inside data already kept. What nothing refers to is left out: the switch tables of the
    original's own code, fragments of unreachable code Ghidra could not disassemble, the jump table at the head of
    DATA. A longword the original relocates (a pointer: the IKBD handler table, the cursor shapes, the message
    table) is written `.long fmp_ghidra_zero+<address>`, so the link relocates it like the C's own. Blocks the
    build supplies itself are left out (EXCLUDED).
  * shadowed.txt -- the entries whose stub loads the inherited registers' shadows (include/regs.h): the result of
    atari/splice/inherited.py's analysis of the original's code, which the stubs need and the build cannot redo
    without the original.

Ghidra's "not code" blocks come from listing.asm (`; N bytes, not code, to X`); the names in the comments from
names.txt's `var` lines; the C's addresses from build/splice/splice.elf (`make splice` first). A reference the C
gains later that data.S lacks fails the standalone build (standalone.py's check_references): rerun this then.
"""
import argparse
import bisect
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import splice                                    # noqa: E402  paths, the PRG reader

DATA_S = HERE / "data.S"
SHADOWED_TXT = HERE / "shadowed.txt"
LISTING = splice.PROJECT / "listing.asm"
NOT_CODE = re.compile(r"([0-9a-f]{6}): ; (\d+) bytes, not code, to ([0-9a-f]{6})")
# "not code" blocks that are code the build writes itself: {address: why}
EXCLUDED = {
    0x24B00: "timer_a_idle_irq, a bare `rte`: the Timer A vector between sounds. standalone.py writes its own there",
}
# original code inside "not code" blocks (Ghidra did not decode it: nothing reaches it), which data.S must never keep:
# {address: (bytes, what)}. used_blocks refuses a kept range that overlaps one
CODE_FRAGMENTS = {
    0x10136: (4, "a bra.w after _start's jmp, before main"),
    0x1181A: (8, "an unreached epilogue (movem.l (sp)+ / unlk / rts) before \"icone\""),
}
PRINTABLE = range(0x20, 0x7f)
STRING_MIN = 4                                   # a shorter printable run stays bytes
BYTES_PER_LINE = 16


def blocks(listing=LISTING):
    """[(start, end)] of the listing's "not code" blocks, end exclusive"""
    found = []
    for line in listing.read_text().splitlines():
        match = NOT_CODE.match(line)
        if match:
            start, last = int(match.group(1), 16), int(match.group(3), 16)
            if last - start + 1 != int(match.group(2)):
                raise SystemExit(f"listing.asm: block at {start:#x} does not add up")
            found.append((start, last + 1))
    return [b for b in found if b[0] not in EXCLUDED]


def c_references(elf=splice.BUILD / "splice.elf"):
    """the program addresses the compiled C holds: its absolute longwords against fmp_ghidra_zero"""
    if not elf.is_file():
        raise SystemExit(f"{elf} is missing: run `make splice` first (it compiles the same C)")
    base, blob, relocations, _ = splice.read_elf(elf)
    return {struct.unpack_from(">I", blob, address - base)[0] for address, kind, symbol in relocations
            if kind == splice.R_68K_32 and symbol == splice.ADDRESS_BASE_SYMBOL}


def pinned(elf=splice.BUILD / "splice.elf"):
    """([(start, end)] of the C's pinned definitions (include/fmp_at.h), {the addresses their pointers hold}): the
    standalone link places them itself, so data.S leaves their bytes out, and what they point to is referred to"""
    ranges, pointers = [], set()
    for _, address, blob, relocated in splice.read_pinned(elf):
        ranges.append((address, address + len(blob)))
        pointers |= {struct.unpack_from(">I", blob, at - address)[0] for at in relocated}
    return sorted(ranges), pointers


def without(blocks_kept, taken):
    """the blocks with the `taken` ranges cut out (a block may split in two)"""
    pieces = []
    for start, end in blocks_kept:
        for lo, hi in taken:
            if lo < end and start < hi:
                if start < lo:
                    pieces.append((start, lo))
                start = max(start, hi)
        if start < end:
            pieces.append((start, end))
    return pieces


def used_blocks(candidates, references, body, fixups):
    """[(first referenced address, end)] of the candidate blocks something refers to, following the pointers in what
    is kept to a fixpoint. An address equal to a block's end (a buffer's end pointer) needs no byte of it."""
    starts = [start for start, _ in candidates]
    lowest, work = {}, list(references)
    while work:
        address = work.pop()
        i = bisect.bisect_right(starts, address) - 1
        if i < 0 or address >= candidates[i][1] or lowest.get(i, address + 1) <= address:
            continue
        end = candidates[i][1]
        lowest[i] = address
        for at in range(address, end):
            if at - splice.GHIDRA_TEXT in fixups:
                work.append(int.from_bytes(body[at - splice.GHIDRA_TEXT:at - splice.GHIDRA_TEXT + 4], "big")
                            + splice.GHIDRA_TEXT)
    kept = [(lowest[i], candidates[i][1]) for i in sorted(lowest)]
    for at, (length, what) in CODE_FRAGMENTS.items():
        if any(start < at + length and at < end for start, end in kept):
            raise SystemExit(f"data.S would keep original code at ${at:05X} ({what}): something refers into it")
    return kept


def var_names():
    names = {}
    for line in (splice.PROJECT / "names.txt").read_text().splitlines():
        parts = line.split()
        if len(parts) > 2 and parts[0] == "var":
            names.setdefault(int(parts[1], 16), parts[2])
    return names


def _quote(chunk):
    return '"' + "".join("\\" + chr(b) if b in b'"\\' else chr(b) for b in chunk) + '"'


def block_source(body, fixups, start, end, names):
    """the lines of one block: .long for a relocated longword, .ascii for a printable run, .byte for the rest"""
    lines = ["", f"\t.section .fmp.data.{start:05x},\"aw\",@progbits", f"| ${start:05X}..${end - 1:05X} ({end - start} B)"]
    at, pending = start, []

    def flush():
        for i in range(0, len(pending), BYTES_PER_LINE):
            lines.append("\t.byte " + ",".join(f"0x{b:02x}" for b in pending[i:i + BYTES_PER_LINE]))
        pending.clear()

    while at < end:
        if at in names:
            flush()
            lines.append(f"| {names[at]}")
        offset = at - splice.GHIDRA_TEXT
        if offset in fixups:
            if at + 4 > end:
                raise SystemExit(f"a fixup at {at:#x} runs past its block's end {end:#x}")
            flush()
            target = int.from_bytes(body[offset:offset + 4], "big") + splice.GHIDRA_TEXT
            lines.append(f"\t.long fmp_ghidra_zero+0x{target:05x}")
            at += 4
            continue
        run = 0
        while (at + run < end and body[offset + run] in PRINTABLE and offset + run not in fixups
               and (run == 0 or at + run not in names)):
            run += 1
        if run >= STRING_MIN:
            flush()
            lines.append(f"\t.ascii {_quote(body[offset:offset + run])}")
            at += run
            continue
        pending.append(body[offset])
        at += 1
    flush()
    return lines


def data_source(original=None, listing=LISTING, references=None):
    original = original or splice.load_prg(splice.ORIGINAL_PRG)
    body, fixups, names = original["body"], set(original["fixups"]), var_names()
    taken, pointed = pinned() if references is None else ([], set())
    references = (c_references() | pointed) if references is None else references
    found = without(used_blocks(blocks(listing), references, body, fixups), taken)
    program_end = splice.GHIDRA_TEXT + len(body)
    for start, end in found:
        if not splice.GHIDRA_TEXT <= start < end <= program_end:
            raise SystemExit(f"block {start:#x}..{end:#x} outside the program")
    lines = ["| Generated by atari/standalone/extract_data.py from the original FULL.PRG -- do not edit.",
             "| The data the C uses, each block at its original (Ghidra) address in the standalone link, from the",
             "| lowest address referred to: the TEXT's \"not code\" blocks (listing.asm) and the DATA segment. A",
             "| relocated longword is a .long against fmp_ghidra_zero (0 in the link, include/addrs.h), which the",
             "| build turns into a GEMDOS fixup. The C's own pinned definitions (include/fmp_at.h) are left out: the",
             "| standalone link places them itself."]
    for start, end in found:
        lines += block_source(body, fixups, start, end, names)
    covered = {a for start, end in found for a in range(start, end)}
    stray = sorted(f + splice.GHIDRA_TEXT for f in fixups if f + splice.GHIDRA_TEXT in covered
                   and not all(a in covered for a in range(f + splice.GHIDRA_TEXT, f + splice.GHIDRA_TEXT + 4)))
    stray += [f + splice.GHIDRA_TEXT for f in fixups for start, _ in found if start - 4 < f + splice.GHIDRA_TEXT < start]
    if stray:          # its bytes would go in as data without their relocation
        raise SystemExit(f"fixups straddling a block's edge: {[hex(a) for a in stray]}")
    return "\n".join(lines) + "\n"


def shadowed_source():
    entries = sorted(splice.shadowed_entries())
    return ("# Generated by atari/standalone/extract_data.py from atari/splice/inherited.py's analysis of the original:\n"
            "# the entries whose stub loads the inherited d4-d7 shadows (include/regs.h). One Ghidra address a line.\n"
            + "".join(f"0x{entry:05x}\n" for entry in entries))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true", help="compare instead of writing")
    options = parser.parse_args()
    outputs = {DATA_S: data_source(), SHADOWED_TXT: shadowed_source()}
    stale = [path for path, text in outputs.items() if not path.is_file() or path.read_text() != text]
    if options.check:
        for path in stale:
            print(f"{path} is out of date: run atari/standalone/extract_data.py")
        return 1 if stale else 0
    for path, text in outputs.items():
        path.write_text(text)
        print(f"{path}: {len(text.splitlines())} lines")
    return 0


if __name__ == "__main__":
    sys.exit(main())
