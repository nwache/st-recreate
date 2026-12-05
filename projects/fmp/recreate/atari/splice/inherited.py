#!/usr/bin/env python3
"""Which original functions read a register their caller left? A byte-level taint analysis of the original's code.

    python3 atari/splice/inherited.py            # the report: each function, the registers it inherits, where

The original compiler keeps d3-d7 and a2/a3/a5/a6 across a call (a callee saves what it uses with movem and puts it
back), so a value a caller holds in one of them is still there inside every callee that leaves it alone. A function
whose result depends on such a value before it writes the register sees its CALLER'S value: the overview's d4, the
take-off marker's d6. The C has no registers to inherit, so each of these is a value it must be handed.

THE TAINT. Per function (names.txt's ranges), a forward may-analysis over its control flow. On entry every tracked
register is the caller's in all four bytes. Each instruction moves that per byte: a move.w replaces the low word only,
an add or subtract carries upward (result byte k is the caller's if any byte at or below k of an input is), an AND
with an immediate clears the bytes its mask zeroes, ext and swap move bytes, a shift or a multiply spreads over the
operand. A caller's byte is REPORTED where it reaches something that matters: a store to memory, a compare or test
(the flags), an address (a base or an index), a divide or multiply, or a call to a function that inherits the
register. Not a read: a movem SAVE (put back unchanged), link / unlk (the frame pointer), and a `move.l rN,<mem>`
the function undoes with a `move.l <mem>,rN` (the TOS stubs park a2 so).

CALLS. A callee keeps d3-d7/a2-a6 unless it writes one without a movem saving it (colour_to_plane_masks hands back
d1-d4): those come back as the callee's, clean. d2 comes back the callee's too (the original compiler keeps it as
scratch), and d2/a2 TOS's after a trap. A callee that inherits a register the caller still holds tainted makes the
caller inherit it: iterated to a fixpoint over the call graph. A jump table or a call through a register ends that
path; the count is reported (`unknown`)."""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import splice                                    # noqa: E402
import callsites                                 # noqa: E402
import prg                                       # noqa: E402
import catalog                                   # noqa: E402

# register glue (the catalog's `regs`): its argument registers are its caller's on purpose -- clean on entry, and a
# use in the caller at each call
ARGUMENTS = {f.entry: tuple(r for r in f.regs if r) for f in catalog.FUNCTIONS if f.regs}

KEPT = ("d2", "d3", "d4", "d5", "d6", "d7", "a2", "a3", "a5", "a6")   # d2: tracked, though the compiler scratches it
ALL = 0b1111                                     # a taint mask: bit k = byte k (from the bottom) is the caller's
TRAP_CLOBBERS = ("d2", "a2")                     # TOS's (d0/d1/a0/a1 are not tracked)
CALL_CLOBBERS = ("d2",)
ENDS_PATH = ("rts", "rte", "rtr", "illegal", "dc")
TARGET = re.compile(r"\$([0-9a-f]+)(?:\.[lw]|\(pc\))?$")
SWITCH = re.compile(r"^jmp \$([0-9a-f]+)\(pc,d[0-7]\.w\)$")
WIDTH = {"b": 1, "w": 2, "l": 4}
MEMORY_MOVE = re.compile(r"^move(?:a)?\.l ([ad][0-7]),(\S+)$")
MEMORY_LOAD = re.compile(r"^move(?:a)?\.l (\S+),([ad][0-7])$")
REGISTER = callsites.REGISTER
ADDRESS_BASE = re.compile(r"\((a[0-7])[,)]|\((a[0-7])\)\+|-\((a[0-7])\)")
INDEX = re.compile(r",([ad][0-7])\.([wl])\)")
CARRY = ("add", "addq", "addi", "addx", "sub", "subq", "subi", "subx", "neg", "negx", "adda", "suba")
LOGIC = ("and", "andi", "or", "ori", "eor", "eori")
SPREAD = ("asl", "asr", "lsl", "lsr", "rol", "ror", "roxl", "roxr")
FLAGS_ONLY = ("cmp", "cmpi", "cmpa", "cmpm", "tst", "btst", "chk")


# Reads the taint finds on a path the values never take (the analysis does not follow values), each checked in the
# listing: {(function entry, register): why}
NEVER_INHERITED = {
    (0x18686, "d5"): "init_unit_table: the index ranges set d5 for every index 1..0x54 before the store at $18712",
    (0x1995E, "a3"): "take_from_hex: a3 is the item's record whenever the item is a unit (< 0xf0), the only case it is read",
    (0x20D60, "d6"): "ai_rebuild_turrets: center_view_on(d5, d6) only when d5 >= 0, and d5 is set with d6 (from -1)",
    (0x19B14, "d6"): "place_item_at: d6 is the unit's barred mask, set when the item is a unit (< 0xf0); the hex tests "
                     "reading it are on the unit path ($19C62, the same test)",
    (0x1B952, "d6"): "overview_screen: case 0x13 (the minimap click) passes the click's point, d6/d7; only a right click's "
                     "find_rect_at yields 0x13, after setting them (no hotkey maps to it)",
    (0x1B952, "d7"): "overview_screen: as its d6",
    (0x10A6E, "d4"): "game_main: turn_landing gets num_players + 1 (a player loop's end) on both paths: they part on "
                     "loading_saved_game twice ($10C0A, $10CC0), and nothing between writes it",
}


def low(width):
    return (1 << width) - 1


def upward(mask, width):
    """the bytes of a `width`-byte add's result that carry a tainted input byte up into them"""
    out, carry = 0, False
    for k in range(width):
        carry = carry or bool(mask >> k & 1)
        out |= carry << k
    return out


def _decode_function(data, fixes, entry, end):
    """[(pc, size, text)] of the function's instructions, decoded in order"""
    out, p, stop = [], entry - splice.GHIDRA_TEXT + prg.HEADER_LEN, end - splice.GHIDRA_TEXT + prg.HEADER_LEN
    while p < stop:
        size, text = prg.decode(data, p, splice.GHIDRA_TEXT, fixes)
        out.append((p - prg.HEADER_LEN + splice.GHIDRA_TEXT, size, text.split(";")[0].strip()))
        p += size
    return out


def _parts(text):
    """(base mnemonic, width, operands)"""
    words = text.split(None, 1)
    mnemonic = words[0] if words else ""
    base, _, size = mnemonic.partition(".")
    operands = callsites._split_operands(words[1]) if len(words) > 1 else []
    return base, WIDTH.get(size, 4), operands


def _target(text):
    match = TARGET.search(text)
    return int(match.group(1), 16) if match else None


def _immediate(operand):
    if not operand.startswith("#"):
        return None
    try:
        return int(operand[2:], 16) if operand.startswith("#$") else int(operand[1:])
    except ValueError:
        return None


def _memory_saves(insns):
    """pcs of the `move.l rN,<mem>` the function undoes with a `move.l <mem>,rN`, a single-register save
    (`move.l d4,-(a7)` ... `move.l (a7)+,d4`) among them: no read"""
    loads = {(m.group(1).replace("(a7)+", "-(a7)"), m.group(2)) for _, _, text in insns for m in [MEMORY_LOAD.match(text)] if m}
    return {pc for pc, _, text in insns for m in [MEMORY_MOVE.match(text)] if m and (m.group(2), m.group(1)) in loads
            and not REGISTER.fullmatch(m.group(2))}


def _saved_and_written(insns):
    """(the kept registers the function saves, those its own instructions write, the functions it calls)"""
    saved, written, calls = set(), set(), set()
    saves = _memory_saves(insns)
    for pc, _, text in insns:
        if pc in saves:                                          # a single-register save (or a parked register)
            saved.add(MEMORY_MOVE.match(text).group(1))
            continue
        base, _, operands = _parts(text)
        if base == "movem" and operands and operands[0].startswith("#"):
            saved |= callsites._movem_registers(int(operands[0].lstrip("#$"), 16), operands[1].startswith("-("))
        elif base in ("jsr", "bsr", "jmp") and _target(text) is not None:
            calls.add(_target(text))
        elif base not in ("link", "unlk"):
            written |= callsites._registers_changed(text)
    return saved, written, calls


def _outs(code):
    """{entry: the kept registers the function can leave changed}: written by it or handed back by a callee, and not
    saved (a movem, a single move.l) -- iterated over the call graph"""
    facts = {entry: _saved_and_written(insns) for entry, insns in code.items()}
    outs = {entry: frozenset((written - saved) & set(KEPT)) for entry, (saved, written, _) in facts.items()}
    changed = True
    while changed:
        changed = False
        for entry, (saved, written, calls) in facts.items():
            handed = set().union(*(outs.get(callee, ()) for callee in calls)) if calls else set()
            out = frozenset(((written | handed) - saved) & set(KEPT))
            if out != outs[entry]:
                outs[entry], changed = out, True
    return outs


class _Step:
    """one instruction's effect on a taint state, and the registers whose caller's bytes it reports"""

    def __init__(self, state):
        self.state, self.used = dict(state), {}       # used: register -> the caller's bytes it read

    def use(self, register, mask):
        if register in self.state and self.state[register] & mask:
            self.used[register] = self.used.get(register, 0) | (self.state[register] & mask)

    def use_addressing(self, operand):
        for match in ADDRESS_BASE.finditer(operand):
            self.use(next(g for g in match.groups() if g), ALL)
        for register, size in INDEX.findall(operand):
            self.use(register, low(WIDTH[size]))

    def taint_of(self, operand, width):
        """the taint a `width`-byte read of `operand` carries (its addressing registers are reported as used)"""
        if REGISTER.fullmatch(operand):
            return self.state.get(operand, 0) & low(width)
        self.use_addressing(operand)
        return 0

    def put(self, register, mask, width):
        """`register`'s low `width` bytes become `mask`; the bytes above it stay"""
        if register in self.state:
            self.state[register] = (self.state[register] & ~low(width) & ALL) | (mask & low(width))


def _apply(text, state):
    """(state after, registers reported) of one instruction that does not transfer control"""
    step = _Step(state)
    base, width, operands = _parts(text)
    if base in ("link", "unlk"):
        step.put(operands[0], 0, 4)
        return step.state, step.used
    if base == "movem":
        if operands[0].startswith("#"):                          # a save: the registers are put back unchanged
            step.use_addressing(operands[1])
        else:
            step.use_addressing(operands[0])
            for register in callsites._movem_registers(int(operands[1].lstrip("#$"), 16), False):
                step.put(register, 0, 4)
        return step.state, step.used
    if base in ("swap",):
        register = operands[0]
        if register in step.state:
            mask = step.state[register]
            step.state[register] = (mask >> 2 | mask << 2) & ALL
        return step.state, step.used
    if base == "exg":
        a, b = operands
        step.state[a], step.state[b] = step.state.get(b, 0), step.state.get(a, 0)
        step.state = {r: m for r, m in step.state.items() if r in KEPT}
        return step.state, step.used
    if base == "ext":
        register = operands[0]
        mask = step.state.get(register, 0)
        if width == 2:                                           # ext.w: byte 1 from byte 0
            step.put(register, (mask & 1) | (mask & 1) << 1, 2)
        else:                                                    # ext.l: bytes 2-3 from byte 1
            top = mask >> 1 & 1
            step.put(register, (mask & 0b11) | top << 2 | top << 3, 4)
        return step.state, step.used
    if base in ("clr", "st", "sf", "scc") and operands:
        if REGISTER.fullmatch(operands[0]):
            step.put(operands[0], 0, width if base == "clr" else 1)
        else:
            step.use_addressing(operands[0])
        return step.state, step.used
    if base in ("pea",):
        step.use_addressing(operands[0])
        return step.state, step.used
    if base in ("nop", "trap", "rts", "rte"):
        return step.state, step.used
    if len(operands) == 1:                                       # neg/not/negx/tst of one operand
        operand = operands[0]
        taint = step.taint_of(operand, width)
        if base == "tst":
            if taint:
                step.use(operand, low(width))
        elif REGISTER.fullmatch(operand):
            step.put(operand, upward(taint, width) if base in CARRY else taint, width)
        elif taint:
            step.use(operand, low(width))
        return step.state, step.used
    if len(operands) != 2:
        return step.state, step.used
    source, dest = operands
    if base == "moveq":
        step.put(dest, 0, 4)
        return step.state, step.used
    if base == "lea":
        step.use_addressing(source)
        step.put(dest, 0, 4)
        return step.state, step.used
    if base in ("movep",):
        step.use_addressing(source if not REGISTER.fullmatch(source) else dest)
        if REGISTER.fullmatch(source):
            step.use(source, low(width))
        else:
            step.put(dest, 0, width)
        return step.state, step.used
    source_taint = step.taint_of(source, 2 if base == "movea" and width == 2 else width)
    dest_is_register = bool(REGISTER.fullmatch(dest))
    if base in ("move", "movea"):
        if dest_is_register:
            if base == "movea" or dest[0] == "a":                # an address register is written whole (.w sign-extends)
                mask = source_taint if width == 4 else (ALL if source_taint & 0b10 else source_taint)
                step.put(dest, mask, 4)
            else:
                step.put(dest, source_taint, width)
        else:
            step.use_addressing(dest)
            if source_taint:
                step.use(source, low(width))                            # a caller's byte stored to memory
        return step.state, step.used
    if base in FLAGS_ONLY:
        dest_taint = step.taint_of(dest, width)
        if base == "btst" and dest_is_register:     # the byte the bit is in; a bit number in a register: the low word
            bit = _immediate(source)
            dest_taint = step.state.get(dest, 0) & (1 << (bit % 32 // 8) if bit is not None else 0b11)
        if source_taint:
            step.use(source, low(width))
        if dest_taint:
            step.use(dest, low(width))
        return step.state, step.used
    if base in ("bset", "bclr", "bchg"):
        if dest_is_register:
            if REGISTER.fullmatch(source) and source_taint:     # a bit number: its low byte
                step.use(source, 1)
        else:
            step.use_addressing(dest)
        return step.state, step.used
    if base in ("muls", "mulu", "divs", "divu"):                # a word source; a word (mul) or long (div) destination
        dest_taint = step.taint_of(dest, 2 if base[:3] == "mul" else 4)
        if source_taint:
            step.use(source, low(2))
        if dest_taint:
            step.use(dest, low(2 if base[:3] == "mul" else 4))
        step.put(dest, ALL if (source_taint or dest_taint) else 0, 4)
        return step.state, step.used
    if not dest_is_register:                                     # an operation into memory: its source is stored
        step.use_addressing(dest)
        if source_taint:
            step.use(source, low(width))
        return step.state, step.used
    dest_taint = step.state.get(dest, 0) & low(width)
    if source == dest and base in ("sub", "suba", "eor"):         # `suba.l a3,a3`: cleared, whatever it held
        step.put(dest, 0, 4 if base == "suba" else width)
    elif base in ("adda", "suba"):
        step.put(dest, upward(source_taint | step.state.get(dest, 0), 4), 4)
    elif base in CARRY:
        step.put(dest, upward(source_taint | dest_taint, width), width)
    elif base in LOGIC:
        immediate = _immediate(source)
        if immediate is not None:
            keep = sum(1 << k for k in range(width) if (immediate >> 8 * k & 0xff) != (0 if base.startswith("and") else 0xff))
            if base.startswith("eor"):
                keep = low(width)
            step.put(dest, dest_taint & keep, width)
        else:
            step.put(dest, source_taint | dest_taint, width)
    elif base in SPREAD:
        count_taint = source_taint & 1 if REGISTER.fullmatch(source) else 0      # a count register: its low 6 bits
        if count_taint:
            step.use(source, low(width))
        step.put(dest, low(width) if dest_taint else 0, width)
    else:                                                        # anything else: a use of both
        if source_taint:
            step.use(source, low(width))
        if dest_taint:
            step.use(dest, low(width))
    return step.state, step.used


def analyse(data=None):
    """({entry: {register: ([pc of each report], the caller's bytes read: a mask)}}, {entry: [pcs of unknown
    transfers]}, ends, outs)"""
    data = data or splice.ORIGINAL_PRG.read_bytes()
    head = prg.parse_header(data)
    fixes = prg.parse_reloc(data, head)
    ends = callsites.function_ends(splice.PROJECT / "names.txt", splice.text_end())
    code = {entry: _decode_function(data, fixes, entry, end) for entry, end in ends.items()}
    def word(address):                                     # a signed word of the TEXT at a Ghidra address
        return prg.s16(prg.rd16(data, address - splice.GHIDRA_TEXT + prg.HEADER_LEN))

    outs = _outs(code)
    for function in catalog.FUNCTIONS:                     # register glue hands back what its row says it does
        if function.outs:
            outs[function.entry] = outs.get(function.entry, frozenset()) | frozenset(function.outs)
    inherits = {entry: {} for entry in code}
    unknown = {}
    changed = True
    while changed:
        changed = False
        for entry, insns in code.items():
            found = _walk(entry, insns, inherits, unknown, outs, word)
            if found != inherits[entry]:
                inherits[entry], changed = found, True
    return inherits, unknown, ends, outs


SWITCH_TABLE = re.compile(r"^move\.w \$([0-9a-f]+)\(pc,(d[0-7])\.w\),\2$")
SWITCH_BOUND = re.compile(r"^cmp\.l #\$([0-9a-f]+),(d[0-7])$")


def _cases(insns, i, word):
    """the case pcs of the compiler's switch ending at insns[i]: `cmp.l #N,dN; bcc default; asl.l #1,dN;
    move.w table(pc,dN.w),dN; jmp base(pc,dN.w)` -- N word offsets from base -- or None for another shape"""
    if i < 4:
        return None
    table, bound = SWITCH_TABLE.match(insns[i - 1][2]), SWITCH_BOUND.match(insns[i - 4][2])
    if not table or not bound:
        return None
    base = int(SWITCH.match(insns[i][2]).group(1), 16)
    return [base + word(int(table.group(1), 16) + 2 * k) for k in range(int(bound.group(1), 16))]


def _walk(entry, insns, inherits, unknown, outs, word):
    at = {pc: i for i, (pc, _, _) in enumerate(insns)}
    saves = _memory_saves(insns)
    found = {}
    unknown[entry] = []

    def report(register, pc, mask):
        pcs, seen = found.get(register, (set(), 0))
        found[register] = (pcs | {pc}, seen | mask)

    def pass_on(callee, state, pc):
        for register, (_, mask) in inherits.get(callee, {}).items():
            if state.get(register, 0) & mask:
                report(register, pc, state[register] & mask)
        for register in ARGUMENTS.get(callee, ()):              # a data register argument: its word (the glue's .w use)
            if state.get(register, 0) & (0b11 if register[0] == "d" else ALL):
                report(register, pc, state[register] & (0b11 if register[0] == "d" else ALL))

    state_in = {0: {r: 0 if r in ARGUMENTS.get(entry, ()) else ALL for r in KEPT}}
    work = [0]
    while work:
        i = work.pop()
        pc, _, text = insns[i]
        base, _, operands = _parts(text)
        target = _target(text)
        successors = []
        if pc in saves:
            state, used = dict(state_in[i]), {}
            successors.append(i + 1)
        elif base in ("jsr", "bsr"):
            state, used = dict(state_in[i]), {}
            if operands and not REGISTER.fullmatch(operands[0]) and target is None:
                _Step(state).use_addressing(operands[0])
            if target is None:
                unknown[entry].append(pc)
            else:
                pass_on(target, state, pc)
            for register in (*CALL_CLOBBERS, *outs.get(target, ())):
                state[register] = 0
            successors.append(i + 1)
        elif base == "trap":
            state, used = dict(state_in[i]), {}
            for register in TRAP_CLOBBERS:
                state[register] = 0
            successors.append(i + 1)
        elif base in ENDS_PATH:
            state, used = state_in[i], {}
        elif base == "jmp" and SWITCH.match(text) and _cases(insns, i, word) is not None:
            state, used = state_in[i], {}                         # a switch: every case it can jump to
            for case_pc in _cases(insns, i, word):
                if case_pc in at:
                    successors.append(at[case_pc])
                else:
                    unknown[entry].append(pc)
        elif base == "jmp":
            state, used = state_in[i], {}
            if target in at:
                successors.append(at[target])
            elif target in inherits:
                pass_on(target, state, pc)                       # a tail call
            else:
                unknown[entry].append(pc)
        elif base == "bra" or callsites.CONDITIONAL.match(base) or base.startswith("db"):
            state, used = dict(state_in[i]), {}
            if base.startswith("db") and operands:
                step = _Step(state)
                if step.state.get(operands[0], 0) & 0b11:
                    used[operands[0]] = step.state[operands[0]] & 0b11
                step.put(operands[0], step.state.get(operands[0], 0) & 0b11, 2)
                state = step.state
            if target in at:
                successors.append(at[target])
            elif target in inherits:
                pass_on(target, state, pc)
            if base != "bra":
                successors.append(i + 1)
        else:
            state, used = _apply(text, state_in[i])
            successors.append(i + 1)
        for register, mask in used.items():
            report(register, pc, mask)
        for j in successors:
            if j >= len(insns):
                continue
            if j not in state_in:
                state_in[j] = dict(state)
                work.append(j)
            else:
                merged = {r: state_in[j][r] | state.get(r, 0) for r in KEPT}
                if merged != state_in[j]:
                    state_in[j] = merged
                    work.append(j)
    return {r: (sorted(pcs), mask) for r, (pcs, mask) in found.items() if (entry, r) not in NEVER_INHERITED}


def main():
    inherits, unknown, _, _ = analyse()
    names = {int(line.split()[1], 16): line.split()[2] for line in open(splice.PROJECT / "names.txt") if line.startswith("fn ")}
    for entry in sorted(inherits):
        if inherits[entry]:
            print(f"${entry:05X} {names.get(entry, '?'):32s} " +
                  "  ".join(f"{r}[{mask:04b}]@" + ",".join(f"{pc:05x}" for pc in pcs[:4])
                            for r, (pcs, mask) in sorted(inherits[entry].items())))
    print("unknown transfers:", sum(len(v) for v in unknown.values()), "in", sum(1 for v in unknown.values() if v), "functions")


if __name__ == "__main__":
    main()
