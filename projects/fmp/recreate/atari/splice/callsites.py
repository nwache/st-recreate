"""Can a function's callers live with GCC code in its place? A static check over every call site.

The stub and GCC keep the registers the original compiler's callers rely on (d3-d7, a2-a6), but not
d0/d1/a0/a1, and nothing about the condition codes. A caller written in C never looks at those after
a call. A caller written in asm, or a function whose result Ghidra misjudged, may: build_move_graph
reads the A0/A1 hex_step_on_board leaves behind. So before a function is spliced, every instruction
that calls it is found, and the straight-line code after the call is read until the next control
transfer:

  * a read of d1, a0 or a1 before the caller writes all of it  -> refused;
  * a read of d0 when the original returns nothing (`result` None), or of d0's upper half when it
    returns a word                                              -> refused;
  * a conditional branch before any instruction that sets the flags, i.e. on the callee's own
    condition codes                                             -> refused.

Call sites are found by OPCODE in the TEXT (jsr abs.l carrying a fixup to the entry, jsr d16(pc),
bsr), not from a linear listing, which desyncs after data in the TEXT and would miss some. A false
positive costs a refused splice (marked `splice=False` in the catalog, with the reason); a missed
caller would cost a wrong program, so the check errs that way.
"""
import re

import prg

JSR_ABS_L, JSR_PC16, BSR_W = 0x4eb9, 0x4eba, 0x6100
BSR_MASK = 0xff00
PATH_BUDGET = 400                # instructions read per call site, over every path from it
SCRATCH = ("d1", "a0", "a1")
STOP = ("rts", "rte", "rtr", "jmp", "jsr", "bsr", "bra", "trap", "dbf", "dbra", "illegal")
NO_FLAGS = ("lea", "pea", "movea", "adda", "suba", "movem", "exg", "link", "unlk", "nop", "move.l a7")
CONDITIONAL = re.compile(r"^b(?!ra|sr)(hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le)\b")
REGISTER = re.compile(r"(?<![$#\w])([da][0-7]|sp)\b")     # not the digits of a hex immediate (`#$a0`)


def _split_operands(text):
    depth, part, parts = 0, "", []
    for ch in text:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append(part.strip())
            part = ""
        else:
            part += ch
    if part.strip():
        parts.append(part.strip())
    return parts


def _movem_registers(mask, predecrement):
    names = [f"d{i}" for i in range(8)] + [f"a{i}" for i in range(8)]
    if predecrement:
        names = names[::-1]
    return {names[bit] for bit in range(16) if mask >> bit & 1}


def _effect(text):
    """(mnemonic, size, {register: bytes read}, {register: bytes written from bit 0}) of one insn."""
    text = text.split(";")[0].strip()
    mnemonic, _, rest = text.partition(" ")
    base, _, size = mnemonic.partition(".")
    operands = _split_operands(rest.strip())
    reads, writes = {}, {}

    def read(operand, width):
        for reg in REGISTER.findall(operand):
            reads[reg] = max(reads.get(reg, 0), width)

    width = {"b": 1, "w": 2, "l": 4}.get(size, 4)
    if base == "movem":
        mask = int(operands[0][2:], 16) if operands[0].startswith("#$") else int(operands[1][2:], 16)
        if operands[0].startswith("#$"):                       # registers -> memory
            for reg in _movem_registers(mask, operands[1].startswith("-(")):
                reads[reg] = 4
            read(operands[1], 4)
        else:                                                  # memory -> registers
            writes.update(dict.fromkeys(_movem_registers(mask, False), 4))
            read(operands[0], 4)
        return base, size, reads, writes
    if not operands:
        return base, size, reads, writes
    if len(operands) == 1:
        operand = operands[0]
        if base == "clr" and REGISTER.fullmatch(operand):
            writes[operand] = width
        elif base == "ext":
            read(operand, 2 if size == "l" else 1)
            writes[operand] = 4 if size == "l" else 2          # ext rewrites from its source width up
        else:
            read(operand, width)
        return base, size, reads, writes
    source, dest = operands[0], operands[-1]
    is_register = REGISTER.fullmatch(dest)
    if base in ("btst", "bset", "bclr", "bchg") and source.startswith("#") and is_register:
        bit = int(source[2:], 16) if source.startswith("#$") else int(source[1:])
        read(dest, bit % 32 // 8 + 1)                          # only the byte holding the bit matters
        return base, size, reads, writes
    if base in ("muls", "mulu", "divs", "divu") and is_register:
        read(source, 2)
        read(dest, 2 if base[:3] == "mul" else 4)
        writes[dest] = 4                                       # the 32-bit product / quotient:remainder
        return base, size, reads, writes
    read(source, 2 if base == "movea" and size == "w" else width)
    if is_register and (base in ("moveq", "lea", "movea") or (base == "move" and dest[0] == "a")):
        writes[dest] = 4                                       # address registers are always written whole
    elif is_register and base == "move":
        writes[dest] = width                                   # move.b / .w define only the low bytes
    else:
        read(dest, width)                                      # add/cmp/... read their destination too
    return base, size, reads, writes


def call_sites(data, head, fixes, entry, load_base):
    """File offsets of the instructions in TEXT that call `entry`."""
    sites = []
    start, end = prg.HEADER_LEN, prg.HEADER_LEN + head["tlen"]
    for p in range(start, end - 2, 2):
        word = prg.rd16(data, p)
        pc_after = load_base + (p - prg.HEADER_LEN) + 2
        if word == JSR_ABS_L and (p + 2 - prg.HEADER_LEN) in fixes:
            hit = prg.rd32(data, p + 2) + load_base == entry
        elif word in (JSR_PC16, BSR_W):
            hit = pc_after + prg.s16(prg.rd16(data, p + 2)) == entry
        elif word & BSR_MASK == BSR_W and word & 0xff:
            hit = pc_after + prg.s8(word & 0xff) == entry
        else:
            hit = False
        if hit:
            sites.append(p)
    return sites


def _target(text):
    match = re.search(r"\$([0-9a-f]+)\s*$", text.split(";")[0].strip())
    return int(match.group(1), 16) if match else None


CALLS = ("jsr", "bsr", "trap", "jmp")


def written_by(data, entry, end, load_base):
    """The scratch registers (d0, d1, a0, a1) the original function between entry and end can leave changed:
    any an instruction can change (_registers_changed), and all of them if it calls anything, traps or
    branches out of its own range."""
    head = prg.parse_header(data)
    fixes = prg.parse_reloc(data, head)
    p, stop, written = entry - load_base + prg.HEADER_LEN, end - load_base + prg.HEADER_LEN, set()
    while p < stop:
        size, text = prg.decode(data, p, load_base, fixes)
        op = text.split()[0].split(".")[0] if text.split() else ""
        is_switch = op == "jmp" and "(pc," in text                 # a jump table inside the function
        if (op in CALLS and not is_switch) or op.startswith("bsr"):
            return {"d0", "d1", "a0", "a1"}
        match = BRANCH_TARGET.search(text.split(";")[0].strip()) if op.startswith("b") else None
        if match and not entry <= int(match.group(1), 16) < end:   # a tail into other code (strcat -> strncat)
            return {"d0", "d1", "a0", "a1"}
        written |= _registers_changed(text)
        p += size
    return written & {"d0", "d1", "a0", "a1"}


READ_ONLY = ("cmp", "cmpa", "cmpi", "cmpm", "tst", "btst", "pea", "chk")
AUTO_MODIFY = re.compile(r"\((a[0-7])\)\+|-\((a[0-7])\)")


def _registers_changed(text):
    """Every register one instruction can leave changed, erring towards too many: a plain register as the
    last operand (whatever the operation), a db<cc>'s counter, both of an exg, an (an)+ / -(an) address register, the list of
    a movem LOAD (not the (a7)+ restore of a saved set), and all of them for a line-A word (the call
    returns values in d0/a0/a1)."""
    words = text.split(None, 1)
    if not words:
        return set()
    op = words[0].split(".")[0]
    if op == "dc":                                              # a jump table's words are data, not code
        return {"d0", "d1", "a0", "a1"} if "line-A" in text else set()
    operands = _split_operands(words[1].split(";")[0]) if len(words) > 1 else []
    changed = {m.group(1) or m.group(2) for operand in operands for m in AUTO_MODIFY.finditer(operand)}
    if op == "movem":
        if operands[-1].startswith("#") and operands[0] != "(a7)+":
            changed |= _movem_registers(int(operands[-1].lstrip("#$"), 16), False)
        return changed
    if op in READ_ONLY:
        return changed
    if op.startswith("db") and operands:                       # dbf / dbcc: the counter
        changed.add(operands[0])
    if op == "exg":
        changed |= set(operands)
    elif operands and REGISTER.fullmatch(operands[-1]):
        changed.add(operands[-1])
    return changed | set(_effect(text)[3])


def check(data, function, load_base, end=None):
    """The reasons `function` cannot be spliced, one per offending read (empty: it can).

    From each call site every path is followed -- both arms of a conditional branch, a `bra` to its
    target, a `dbf` both ways -- until the scratch registers are all rewritten, a call or return ends
    the path, or PATH_BUDGET instructions have been read for that site.
    """
    head = prg.parse_header(data)
    fixes = prg.parse_reloc(data, head)
    text_end = prg.HEADER_LEN + head["tlen"]
    problems = []
    # d1/a0/a1 the stub keeps (splice.py); only one the original itself writes can be an output a caller
    # reads. Without the function's end, assume it writes them all.
    outputs = written_by(data, function.entry, end, load_base) if end else set(SCRATCH)
    watched = dict.fromkeys((r for r in SCRATCH if r in outputs), 0)     # register -> low bytes the caller defined
    if function.result is None and not function.returns_zero:
        watched["d0"] = 0
    elif function.result == "w":
        watched["d0"] = 2                                       # the result word is defined, not the rest
    for site in call_sites(data, head, fixes, function.entry, load_base):
        where = load_base + site - prg.HEADER_LEN
        start = site + prg.decode(data, site, load_base, fixes)[0]
        work, seen, budget = [(start, tuple(sorted(watched.items())), False)], set(), PATH_BUDGET
        while work and budget > 0:
            p, live_items, flags_set = work.pop()
            if (p, live_items, flags_set) in seen or not prg.HEADER_LEN <= p < text_end:
                continue
            seen.add((p, live_items, flags_set))
            live = dict(live_items)
            while live and budget > 0:
                budget -= 1
                size, text = prg.decode(data, p, load_base, fixes)
                mnemonic = text.split()[0] if text.split() else ""
                op = mnemonic.split(".")[0]
                target = _target(text)
                target_at = None if target is None else target - load_base + prg.HEADER_LEN
                if CONDITIONAL.match(mnemonic):
                    if not flags_set:
                        problems.append(f"${where:x}: branches on the callee's condition codes ({text.strip()})")
                        break
                    if target_at is not None:
                        work.append((target_at, tuple(sorted(live.items())), flags_set))
                    p += size
                    continue
                if op in ("dbf", "dbra") or op.startswith("db"):
                    if target_at is not None:
                        work.append((target_at, tuple(sorted(live.items())), flags_set))
                    p += size
                    continue
                if op == "bra" and target_at is not None:
                    p = target_at
                    continue
                if op in STOP:
                    break
                base, _, reads, writes = _effect(text)
                for reg, width in reads.items():
                    if reg in live and width > live[reg]:
                        problems.append(f"${where:x}: reads {reg} the callee left ({text.strip()})")
                        live.pop(reg)
                for reg, width in writes.items():
                    if reg in live:
                        live[reg] = max(live[reg], width)
                        if live[reg] >= 4:
                            live.pop(reg)
                dest_is_address = text.rstrip().endswith(("a7", "sp")) or re.search(r",a[0-7]\s*$", text)
                if not (base in NO_FLAGS or (base in ("addq", "subq") and dest_is_address)):
                    flags_set = True
                p += size
    return sorted(set(problems))


def function_ends(names_txt, text_end=None):
    """entry -> the next function's entry, from names.txt's fn lines; the last one ends at text_end if given."""
    starts = sorted(int(line.split()[1], 16) for line in open(names_txt) if line.startswith("fn "))
    return dict(zip(starts, starts[1:] + ([text_end] if text_end else [])))


JMP_BYTES = 6                    # the `jmp (xxx).l` a spliced entry becomes
BRANCH_TARGET = re.compile(r"\$([0-9a-f]+)(?:\.[lw]|\(pc\))?$")    # bra $x / jsr $x.l / jsr $x(pc) / dbf d0,$x


def branch_targets(data, ends, load_base):
    """{target: [source function entries]} for every branch, call and jump whose target the listing can
    read, decoded function by function (names.txt's ranges), so data in the TEXT cannot desync it."""
    head = prg.parse_header(data)
    fixes = prg.parse_reloc(data, head)
    targets = {}
    for entry, end in ends.items():
        p, stop = entry - load_base + prg.HEADER_LEN, end - load_base + prg.HEADER_LEN
        while p < stop:
            size, text = prg.decode(data, p, load_base, fixes)
            op = text.split()[0] if text.split() else ""
            if op[:1] in ("b", "d", "j") and not op.startswith(("btst", "bset", "bclr", "bchg", "dc")):
                match = BRANCH_TARGET.search(text.split(";")[0].strip())
                if match and not int(match.group(1), 16) & 1:      # an odd "target" is data the listing decoded
                    targets.setdefault(int(match.group(1), 16), []).append(entry)
            p += size
    return targets


UNCONDITIONAL = ("bra", "jmp", "rts", "rte", "rtr")


def entry_problems(function, ends, targets, spliced=(), data=None, load_base=0x10000):
    """Why the six bytes at `function`'s entry cannot become a jmp (empty: they can). The entry must start a
    names.txt function at least JMP_BYTES long, and no code outside the function may branch into the bytes
    after the entry: the jmp overwrites them -- unless that code is itself a spliced function's (entries in
    `spliced`), which never runs once its own entry jumps away (strcat falls into strncat's body). With the
    program's `data`, the code from the entry must also run on through the six bytes: an unconditional transfer
    ending inside them leaves bytes after it that may be data (copy_protection_check_sv is a 4-byte bra, then the
    protection's header). (Fixups under the jmp are splice.py's check.)"""
    entry = function.entry
    if entry not in ends:
        return [f"{entry:#x} starts no names.txt function"]
    if ends[entry] - entry < JMP_BYTES:
        return [f"{ends[entry] - entry} bytes long, shorter than the jmp"]
    found = [f"{source:#x} branches to {target:#x}, inside the jmp" for target in range(entry + 1, entry + JMP_BYTES)
             for source in targets.get(target, ()) if source != entry and source not in spliced]
    at = entry
    while data is not None and at < entry + JMP_BYTES:
        size, text = prg.decode(data, at - load_base + prg.HEADER_LEN, load_base)
        at += size
        if text.split() and text.split()[0].split(".")[0] in UNCONDITIONAL and at < entry + JMP_BYTES:
            found.append(f"`{text}` ends at {at:#x}, inside the jmp: the bytes after it may be data")
            break
    return found


def check_all(data, functions, load_base, ends=None):
    ends = ends or {}
    return {f.name: check(data, f, load_base, ends.get(f.entry)) for f in functions}


if __name__ == "__main__":                                      # report over the catalog
    import sys
    from pathlib import Path
    here = Path(__file__).resolve().parent
    sys.path.insert(0, str(here.parents[1]))
    import catalog
    image = (here.parents[2] / "bin" / "FULL.PRG").read_bytes()
    for name, found in check_all(image, catalog.FUNCTIONS, 0x10000, function_ends(here.parents[2] / "names.txt")).items():
        print(f"{name}: {'ok' if not found else '; '.join(found)}")
