#!/usr/bin/env python3
"""Port names from one GEMDOS .PRG to another that links the same code (shared library / runtime).

Two executables built by the same toolchain from overlapping sources carry byte-identical copies
of their library functions, differing only in the relocated absolute longwords (which hold each
program's own addresses). So: take every named function of the SOURCE program, mask the reloc
slots inside its body, and search the TARGET program's TEXT for that byte pattern. A hit counts
only if the target's relocation table has fixups at exactly the same relative positions — no more,
no fewer — which rules out coincidental matches of short code.

Each hit then propagates through its reloc slots: slot k of the source body points at a named
source function/variable, slot k of the target body points at the target's copy of it. Those are
emitted with the `# ctx` tag (inferred from context, not a body read — see CLAUDE.md conventions).

Identical bodies that occur several times (e.g. two copies of one OS-binding module) are paired in
address order when both programs hold the same number of copies (also tagged `# ctx`), and reported
as ambiguous otherwise.

Usage:
  python3 port_names.py SRC.PRG SRC_names.txt SRC_decomp.c DST.PRG [DST_names.txt]
                        [--base ADDR] [--min-size N] [--shared]

SRC_decomp.c supplies function extents (its FUNCTION INDEX, written by ExportDecompC.java).
DST_names.txt, if given, is the target's existing map: those addresses/names are not re-emitted.
--shared also lists unnamed source functions with a unique identical target copy (comment lines):
a map of the code both programs share, to name once and port. Output is names.txt lines on stdout,
a summary on stderr. Addresses are Ghidra addresses (image offset + --base, default 0x10000).
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prg                                        # noqa: E402

DEFAULT_BASE = 0x10000
DEFAULT_MIN_SIZE = 12      # bytes; shorter bodies (rts stubs, 2-insn thunks) match by chance
RELOC_SLOT = 4             # a relocated longword
CTX_TAG = "# ctx"
INSN_ALIGN = 2             # 68000 instructions sit on even addresses

INDEX_LINE = re.compile(r"^//\s+([0-9a-f]{8})\s+(\S+)\s+(\d+) bytes$")
NAME_LINE = re.compile(r"^(fn|var)\s+(0x[0-9a-fA-F]+)\s+(\S+)")


class Prg:
    """A .PRG's TEXT+DATA image and its fixup set, addressed by Ghidra address."""

    def __init__(self, path, base):
        raw = Path(path).read_bytes()
        head = prg.parse_header(raw)
        self.base = base
        self.tlen = head["tlen"]
        self.image = raw[prg.HEADER_LEN:prg.HEADER_LEN + head["tlen"] + head["dlen"]]
        self.fixups = prg.parse_reloc(raw, head)

    def pointer_at(self, offset):
        """The relocated longword at image `offset`, as a Ghidra address."""
        return prg.rd32(self.image, offset) + self.base

    def fixups_in(self, start, size):
        """Relative positions of fixups that lie wholly inside [start, start+size)."""
        return sorted(f - start for f in self.fixups if start <= f and f + RELOC_SLOT <= start + size)

    def fixups_touching(self, start, size):
        """Relative positions of every fixup overlapping [start, start+size) — a partial one counts."""
        return sorted(f - start for f in self.fixups if f + RELOC_SLOT > start and f < start + size)


def read_index(decomp_path):
    """{address: (name, size)} from a decomp.c FUNCTION INDEX."""
    index = {}
    for line in Path(decomp_path).read_text(errors="replace").splitlines():
        m = INDEX_LINE.match(line)
        if m:
            index[int(m.group(1), 16)] = (m.group(2), int(m.group(3)))
        elif index and not line.startswith("//"):
            break                                     # the index is one leading comment block
    return index


def read_names(names_path):
    """{address: (kind, name)} for the fn/var directives of a names.txt."""
    names = {}
    if names_path:
        for line in Path(names_path).read_text().splitlines():
            m = NAME_LINE.match(line.strip())
            if m:
                names[int(m.group(2), 16)] = (m.group(1), m.group(3))
    return names


def body_pattern(binary, start, size):
    """Regex matching the body at Ghidra address `start` with its reloc slots wildcarded."""
    offset = start - binary.base
    body = binary.image[offset:offset + size]
    slots = binary.fixups_in(offset, size)
    parts, cursor = [], 0
    for slot in slots:
        parts.append(re.escape(body[cursor:slot]))
        parts.append(b"." * RELOC_SLOT)
        cursor = slot + RELOC_SLOT
    parts.append(re.escape(body[cursor:]))
    return b"".join(parts), slots


def find_copies(src, dst, start, size):
    """Ghidra addresses in dst TEXT holding the src body at `start`, reloc layout included."""
    pattern, slots = body_pattern(src, start, size)
    if src.fixups_touching(start - src.base, size) != slots:
        return []                                     # body cut through a fixup: extent is unreliable
    hits = []
    for m in re.finditer(b"(?=(" + pattern + b"))", dst.image[:dst.tlen], re.DOTALL):
        at = m.start()
        if at % INSN_ALIGN == 0 and dst.fixups_touching(at, size) == slots:
            hits.append(at + dst.base)
    return hits


def match_functions(src, dst, candidates):
    """Pair src function addresses with dst copies. Returns (pairs, ambiguous).

    pairs: [(src_addr, dst_addr, ordered)] — `ordered` when paired by address order among
    identical bodies. ambiguous: [(src_addrs, dst_addrs)] groups that could not be paired.
    """
    groups = {}                                       # identical bodies share one hit list
    for start, size in candidates:
        hits = tuple(find_copies(src, dst, start, size))
        if hits:
            groups.setdefault(hits, []).append(start)
    pairs, ambiguous = [], []
    for hits, starts in groups.items():
        starts.sort()
        if len(starts) == len(hits):
            ordered = len(hits) > 1
            pairs += [(s, d, ordered) for s, d in zip(starts, hits)]
        else:
            ambiguous.append((starts, list(hits)))
    return pairs, ambiguous


def propagate(src, dst, pairs, index):
    """(src_target, dst_target) pointer pairs read through the reloc slots of matched bodies."""
    links = []
    for s, d, _ordered in pairs:
        size = index[s][1]
        for slot in src.fixups_in(s - src.base, size):
            links.append((src.pointer_at(s - src.base + slot), dst.pointer_at(d - dst.base + slot)))
    return links


def port(src, dst, index, src_names, dst_names, min_size, shared):
    """Return (lines, report) — names.txt lines for dst, and summary strings."""
    named = [(a, index[a][1]) for a, (kind, _n) in src_names.items()
             if kind == "fn" and a in index and index[a][1] >= min_size]
    pairs, ambiguous = match_functions(src, dst, named)

    out = {}                                          # dst_addr -> (kind, name, tag, origin)
    conflicts = []

    def emit(dst_addr, kind, name, tag, origin):
        if dst_addr in dst_names or any(n == name for _k, n in dst_names.values()):
            return
        prior = out.get(dst_addr)
        if prior and prior[1] != name:
            conflicts.append("0x%08x: %s vs %s" % (dst_addr, prior[1], name))
        elif any(p[1] == name and a != dst_addr for a, p in out.items()):
            conflicts.append("%s -> 0x%08x and another address" % (name, dst_addr))
        elif not prior or (prior[2] and not tag):     # a direct match outranks an inferred one
            out[dst_addr] = (kind, name, tag, origin)

    for s, d, ordered in pairs:
        emit(d, "fn", src_names[s][1], CTX_TAG if ordered else "", s)
    for s_target, d_target in propagate(src, dst, pairs, index):
        if s_target in src_names:
            kind, name = src_names[s_target]
            emit(d_target, kind, name, CTX_TAG, s_target)

    lines = ["%s 0x%08x %s%s" % (k, a, n, "  " + t if t else "")
             for a, (k, n, t, _o) in sorted(out.items())]
    matched_src = {s for s, _d, _o in pairs}
    report = ["%d named source functions >= %d bytes; %d matched in target (%d by address order)"
              % (len(named), min_size, len(pairs), sum(1 for p in pairs if p[2])),
              "%d names emitted (%d inferred through pointers)"
              % (len(out), sum(1 for v in out.values() if v[3] not in matched_src))]
    report += ["ambiguous: src %s <-> dst %s" % (" ".join("0x%x" % a for a in ss),
                                                 " ".join("0x%x" % a for a in ds))
               for ss, ds in ambiguous]
    report += ["conflict (skipped): " + c for c in conflicts]

    if shared:
        unnamed = [(a, sz) for a, (_n, sz) in index.items() if a not in src_names and sz >= min_size]
        upairs, _amb = match_functions(src, dst, unnamed)
        unique = sorted((s, d) for s, d, ordered in upairs if not ordered)
        lines.append("")
        lines.append("# shared unnamed code (src address <-> dst address, byte-identical):")
        lines += ["# shared %s 0x%08x <-> 0x%08x  %d bytes" % (index[s][0], s, d, index[s][1])
                  for s, d in unique]
        report.append("%d unnamed source functions have a unique identical copy in target" % len(unique))
    return lines, report


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("src_prg")
    ap.add_argument("src_names")
    ap.add_argument("src_decomp")
    ap.add_argument("dst_prg")
    ap.add_argument("dst_names", nargs="?")
    ap.add_argument("--base", type=lambda x: int(x, 0), default=DEFAULT_BASE)
    ap.add_argument("--min-size", type=int, default=DEFAULT_MIN_SIZE)
    ap.add_argument("--shared", action="store_true")
    a = ap.parse_args()
    lines, report = port(Prg(a.src_prg, a.base), Prg(a.dst_prg, a.base), read_index(a.src_decomp),
                         read_names(a.src_names), read_names(a.dst_names), a.min_size, a.shared)
    print("# ported by tools/port_names.py from %s" % Path(a.src_prg).name)
    print("\n".join(lines))
    for r in report:
        print(r, file=sys.stderr)


if __name__ == "__main__":
    main()
