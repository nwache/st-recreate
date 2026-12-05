#!/usr/bin/env python3
"""Does any original instruction still run in the spliced FULL.PRG, other than the entries' jmps? A static proof.

    python3 atari/splice/reach.py        # the report for build/splice/splice.elf (splice.py runs the check itself)

The roots are where control can enter the original's TEXT: the program's entry ($10000), and every code address the
C hands out -- an absolute longword in the compiled code that is a names.txt function entry (an exception vector it
installs, a routine it Supexec's, a handler it chains). From a root, an entry the splice patched runs only its jmp to
the stub: the walk stops there, as it does at an entry that is only a `bra` / `jmp` to a patched one (the Supexec'd
copy_protection_check_sv, whose jmp would overwrite the data after it). Anything else runs original code: an unspliced function, or a spliced one entered
past its first six bytes (a branch into its body). Such a function is REACHED, and its own calls and branches are
followed in turn (switch tables resolved as inherited.py does). A call through a register in a reached function
cannot be followed and is reported too. The splice is complete when nothing is reached.
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import splice                                    # noqa: E402
import callsites                                 # noqa: E402
import inherited                                 # noqa: E402
import prg                                       # noqa: E402

TRANSFERS = ("jsr", "bsr", "jmp", "bra", "db")   # bcc too, through callsites.CONDITIONAL
# Absolute longwords in the C that equal a function entry but are data, each checked in the source: {address: why}
NOT_CODE = {
    0x262DC: "src/protection.c: PROTECTION_BUFFER + SECTOR_BYTES, the sector buffer's end the DMA address is compared "
             "with (the buffer sits in TEXT just before copy_protection_check_body)",
}


def roots_in_code(relocations, blob, base, entries):
    """the function entries the compiled code holds as absolute longwords against the address base"""
    found = set()
    for address, kind, symbol in relocations:
        if kind != splice.R_68K_32 or symbol != splice.ADDRESS_BASE_SYMBOL:
            continue
        value = int.from_bytes(blob[address - base:address - base + 4], "big")
        if value in entries and value not in NOT_CODE:
            found.add(value)
    return found


def _targets(data, fixes, entry, end):
    """(the addresses the function can transfer to, the pcs of its calls through a register)"""
    insns = inherited._decode_function(data, fixes, entry, end)

    def word(address):
        return prg.s16(prg.rd16(data, address - splice.GHIDRA_TEXT + prg.HEADER_LEN))

    targets, indirect = set(), []
    for i, (pc, _, text) in enumerate(insns):
        base, _, operands = inherited._parts(text)
        if not (base.startswith(TRANSFERS) or callsites.CONDITIONAL.match(base)):
            continue
        if base == "jmp" and inherited.SWITCH.match(text):
            cases = inherited._cases(insns, i, word)
            if cases is None:
                indirect.append(pc)
            else:
                targets |= set(cases)
            continue
        target = inherited._target(text)
        if target is not None:
            targets.add(target)
        elif base in ("jsr", "jmp"):
            indirect.append(pc)
    return targets, indirect


def _jumps_to(data, fixes, entry):
    """the target of a bra / jmp that is the entry's first instruction (copy_protection_check_sv's `bra.w`), else None"""
    _, text = prg.decode(data, entry - splice.GHIDRA_TEXT + prg.HEADER_LEN, splice.GHIDRA_TEXT, fixes)
    base = text.split()[0].split(".")[0] if text.split() else ""
    return inherited._target(text) if base in ("bra", "jmp") else None


def reached(roots, spliced, data=None):
    """{entry of each function original code runs in: the address that first reached it}, {entry: indirect pcs}"""
    data = data or splice.ORIGINAL_PRG.read_bytes()
    head = prg.parse_header(data)
    fixes = prg.parse_reloc(data, head)
    ends = callsites.function_ends(splice.PROJECT / "names.txt", splice.text_end())
    starts = sorted(ends)

    def owner(address):
        import bisect
        i = bisect.bisect_right(starts, address) - 1
        return starts[i] if i >= 0 and address < ends[starts[i]] else None

    seen, indirect, work = {}, {}, [(root, None) for root in sorted(roots)]
    while work:
        address, source = work.pop()
        if address in spliced:                   # the patched jmp: straight to the C
            continue
        entry = owner(address)
        if entry == address and _jumps_to(data, fixes, entry) in spliced:
            continue                             # an entry that is only a jump to a patched one: a jmp like theirs
        if entry is None:
            seen.setdefault(address, source)     # outside every function: original bytes all the same
            continue
        if entry in seen:
            continue
        seen[entry] = source if source is not None else address
        targets, calls = _targets(data, fixes, entry, ends[entry])
        if calls:
            indirect[entry] = calls
        work += [(target, entry) for target in targets if not entry <= target < ends[entry] or target == entry]
    return seen, indirect


def check(elf):
    """the report lines (empty: no original function can run)"""
    base, blob, relocations, _ = splice.read_elf(elf)
    ends = callsites.function_ends(splice.PROJECT / "names.txt", splice.text_end())
    roots = {splice.GHIDRA_TEXT} | roots_in_code(relocations, blob, base, set(ends))
    spliced = {f.entry for f in splice.SPLICES}
    seen, indirect = reached(roots, spliced)
    names = {int(line.split()[1], 16): line.split()[2] for line in open(splice.PROJECT / "names.txt")
             if line.startswith("fn ")}
    lines = [f"  ${entry:05X} {names.get(entry, '?'):30s} reached from "
             + (f"${source:05X} {names.get(source, '')}" if source != entry else "a root")
             for entry, source in sorted(seen.items())]
    lines += [f"  ${entry:05X} {names.get(entry, '?'):30s} calls through a register at "
              + ", ".join(f"${pc:05X}" for pc in pcs) for entry, pcs in sorted(indirect.items())]
    return lines


def main():
    lines = check(splice.BUILD / "splice.elf")
    print("\n".join(lines) if lines else "no original function is reachable (the patched entries' jmps, and the code "
          "outside any function the C hands out: see atari/splice/README.md)")
    return 1 if lines else 0


if __name__ == "__main__":
    sys.exit(main())
