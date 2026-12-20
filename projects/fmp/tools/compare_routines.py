#!/usr/bin/env python3
"""Compare the routines two programs share by name: equal bytes, or bytes that differ only where an address does.

    python3 tools/compare_routines.py bin/FULL.PRG listing.asm 0x30e6e bin/EMBLEMES.TOS emblemes/listing.asm 0x1cca2 \\
        [name ...]

Each program is given as its PRG, its Ghidra listing (ExportListing.java) and its small-data base (a4); the names.txt
beside each listing gives its functions' and globals' names. FULL.PRG and EMBLEMES.TOS link the same library at
different addresses with different a4 bases, so a routine they share differs in its bytes wherever an instruction
holds an address. The compare goes line by line through both listings, with the PRG's own bytes under each line,
data Ghidra left inside a routine ("N bytes, not code") included:
  - equal bytes are equal (an address they hold still pairs, below);
  - else the two lines must be the same instruction, the same length, and every byte that differs must lie in an
    address the instruction holds -- a relocated long (the PRG's fixups), a `(d16,A4)` or `(d16,PC)` displacement,
    a branch's -- whose TARGET (the long, a4 + d, pc + d) pairs, below. A (d8,PC,Xn) operand stays bytes;
  - a call or a jump may differ in its reach (jsr x.l against bsr.b x) when its targets pair; a call (jsr / bsr) and a
    jump (jmp) are not the same.
Two targets PAIR when both lie inside the routine, on the same line and at the same byte of it, or else when, over the
whole run, the pairing is one to one (a FULL.PRG address always with the same EMBLEMES.TOS address and back) and the
two names.txt files do not name them differently. The pairs are judged once every routine is compared, by the routines
still found the same (one that differs has no say): a pair that clashes marks every routine that used it.

Data Ghidra appended after a routine's last instruction counts only where the routine points into it (a string it
pushes); the next, unnamed block is left out. Data outside the routine that it reaches (a table through `lea x.l`) is
paired, not compared. A routine whose lines are the same still depends on what it reaches: a routine whose entry it
holds (a call, a jump, a pea, a vector it installs); the verdict names any such routine, reached in turn, that
differs. Prints, per routine, `same` or the first thing that is not.
"""
import re
import struct
import sys
from collections import defaultdict
from pathlib import Path

HEADER = re.compile(r'^; (\S+) @ ([0-9a-f]{8})$')
INSN = re.compile(r'^([0-9a-f]{6}): ([0-9a-f]+)\s+(\S+)\s*([^;]*?)\s*(?:;\s*(.*))?$')
DATA = re.compile(r'^([0-9a-f]{6}): ; (\d+) bytes, not code')
DISPLACEMENT = re.compile(r'\((-?0x[0-9a-f]+|-?\d+),(A4|PC)\)')        # (d16,A4), (d16,PC); a (d8,PC,Xn)
                                                                          # stays bytes: it must be equal
BRANCH = re.compile(r'^(b[a-z]{2}|bra|bsr|db[a-z]{1,2})(\.[bwl])?$')
CALL = re.compile(r'^(jsr|bsr|jmp)(\.[bwl])?$')
RETURNS = ('jsr', 'bsr')                                                  # a call comes back; a jmp does not
PC_JUMPS = (0x4eba, 0x4efa)                                               # jsr (d16,PC), jmp (d16,PC)
NAMED = re.compile(r'^(?:fn|var) 0x([0-9a-f]+) (\S+)')                  # a names.txt function or global
GHIDRA_BASE = 0x10000                                                     # Ghidra address = image offset + this
PRG_HEADER = 0x1c
FIXUP_SKIP = 1                                                            # a fixup step of 1: 254 bytes, no fixup
FIXUP_LONG_STEP = 254


class Program:
    """a PRG's image and fixups, its listing's routines (name -> (entry, [line])) and the names it gives addresses;
    a line is (kind 'insn' / 'data', address, length, mnemonic, operands, comment)"""

    def __init__(self, prg, listing, a4):
        raw = open(prg, 'rb').read()
        text, data, _ = struct.unpack('>III', raw[2:14])
        symbols, = struct.unpack('>I', raw[14:18])
        self.image = raw[PRG_HEADER:PRG_HEADER + text + data]
        self.fixups = set()
        at = PRG_HEADER + text + data + symbols
        offset, = struct.unpack('>I', raw[at:at + 4])
        at += 4
        if offset:
            self.fixups.add(offset)
            while raw[at]:
                step = raw[at]
                at += 1
                offset += FIXUP_LONG_STEP if step == FIXUP_SKIP else step
                if step != FIXUP_SKIP:
                    self.fixups.add(offset)
        self.a4 = a4
        self.routines, self.names, self.entries = {}, {}, {}
        names_txt = Path(listing).with_name('names.txt')            # beside each listing in this project
        for line in open(names_txt) if names_txt.exists() else ():
            named = NAMED.match(line)
            if named:
                self.names[int(named.group(1), 16)] = named.group(2)
        name = None
        for line in open(listing):
            line = line.rstrip('\n')
            header = HEADER.match(line)
            if header:
                name, entry = header.group(1), int(header.group(2), 16)
                self.routines[name] = (entry, [])
                self.names[entry] = name
                self.entries[entry] = name
            elif line.startswith('; ----'):
                name = None
            elif name:
                data, insn = DATA.match(line), INSN.match(line)
                if data:
                    self.routines[name][1].append(('data', int(data.group(1), 16), int(data.group(2)), '', '', ''))
                elif insn:
                    self.routines[name][1].append(('insn', int(insn.group(1), 16), len(insn.group(2)) // 2,
                                                   insn.group(3), insn.group(4), insn.group(5) or ''))

    def bytes_at(self, address, length):
        return self.image[address - GHIDRA_BASE:address - GHIDRA_BASE + length]

    def fixed_long(self, address):
        """the relocated long at `address` as a Ghidra address, or None when the PRG has no fixup there"""
        if address - GHIDRA_BASE not in self.fixups:
            return None
        return struct.unpack('>I', self.bytes_at(address, 4))[0] + GHIDRA_BASE

    def routine_at(self, target):
        """the routine whose listing starts at `target`, if any"""
        return self.entries.get(target)

    def name_of(self, target):
        """the routine or global names.txt (or the listing) puts at `target`, if any"""
        return self.names.get(target)


class Pairing:
    """every target pair the compare used, with the routine and line that used it; judged once the run is over, so
    a pair that clashes is charged to every routine that used it, wherever the first one was made"""

    def __init__(self):
        self.uses = []                                              # (a, b, routine, where)

    def pair(self, a, b, routine, where):
        self.uses.append((a, b, routine, where))
        return True

    def conflicts(self, first, second, voters):
        """{routine: [why]}: a FULL.PRG address paired with two EMBLEMES.TOS addresses or the reverse, or a pair the
        two programs name differently -- over the pairs the `voters` used (a routine already found to differ has
        no say: its addresses need not pair)"""
        uses = [use for use in self.uses if use[2] in voters]
        forward, back = defaultdict(set), defaultdict(set)
        for a, b, _, _ in uses:
            forward[a].add(b)
            back[b].add(a)
        found = defaultdict(list)
        for a, b, routine, where in uses:
            name_a, name_b = first.name_of(a), second.name_of(b)
            if len(forward[a]) > 1:
                found[routine].append(f"{where}: {a:#x} goes to {', '.join(f'{x:#x}' for x in sorted(forward[a]))}")
            elif len(back[b]) > 1:
                found[routine].append(f"{where}: {b:#x} comes from {', '.join(f'{x:#x}' for x in sorted(back[b]))}")
            elif name_a and name_b and name_a != name_b:
                found[routine].append(f"{where}: {a:#x} is {name_a}, {b:#x} is {name_b}")
        return found


def held_addresses(program, line):
    """{offset in the instruction: (length, target)} for each address the instruction holds"""
    _, address, length, mnemonic, operands, _ = line
    code = program.bytes_at(address, length)
    held = {}
    for offset in range(2, length - 3):
        long = program.fixed_long(address + offset)
        if long is not None:
            held[offset] = (4, long)
    free = [offset for offset in range(2, length - 1, 2) if not any(o <= offset < o + 4 for o in held)]
    for match in DISPLACEMENT.finditer(operands):
        value, base_register = int(match.group(1), 0), match.group(2)
        word = value & 0xffff
        offset = next((o for o in free if struct.unpack('>H', code[o:o + 2])[0] == word), None)
        if offset is not None:                                              # a 16-bit displacement
            held[offset] = (2, (program.a4 if base_register == 'A4' else address + offset) + value)
            free.remove(offset)
            continue
    if struct.unpack('>H', code[:2])[0] in PC_JUMPS:                     # jsr / jmp (d16,PC): the extension word
        held[2] = (2, address + 2 + struct.unpack('>h', code[2:4])[0])
    if BRANCH.match(mnemonic):
        if mnemonic.startswith('db') or code[1] == 0:
            held[2] = (2, address + 2 + struct.unpack('>h', code[2:4])[0])
        elif code[1] == 0xff:
            held[2] = (4, address + 2 + struct.unpack('>i', code[2:6])[0])
        else:
            held[1] = (1, address + 2 + struct.unpack('>b', code[1:2])[0])
    return held


def compare(first, second, name, pairing, calls):
    """None when routine `name` is the same in both programs, else a description of the first line that is not;
    the routines it calls (by FULL.PRG's names) are added to `calls`"""
    (entry_a, body_a), (entry_b, body_b) = first.routines[name], second.routines[name]
    body_a, body_b = own_lines(first, body_a), own_lines(second, body_b)
    end_a = body_a[-1][1] + body_a[-1][2] if body_a else entry_a
    end_b = body_b[-1][1] + body_b[-1][2] if body_b else entry_b

    def line_of(body, target):
        """(line index, offset into it) of an address inside the routine"""
        return next(((i, target - line[1]) for i, line in enumerate(body) if line[1] <= target < line[1] + line[2]),
                    None)

    def pairs(target_a, target_b, where):
        inside_a, inside_b = entry_a <= target_a < end_a, entry_b <= target_b < end_b
        if inside_a or inside_b:                 # the same line, the same byte of it (a call's reach may shift both)
            return inside_a and inside_b and line_of(body_a, target_a) == line_of(body_b, target_b)
        return pairing.pair(target_a, target_b, name, where)

    for index, (a, b) in enumerate(zip(body_a, body_b)):
        where = f"{name} line {index} ({a[1]:06x} {a[3]} {a[4]} | {b[1]:06x} {b[3]} {b[4]})"
        if a[0] != b[0]:
            return where
        if a[0] == 'data':
            if a[2] != b[2] or not same_data(first, second, a[1], b[1], a[2], pairing, name, where):
                return where
            continue
        held_a, held_b = held_addresses(first, a), held_addresses(second, b)
        calls.update(first.routine_at(target) for _, target in held_a.values()
                     if first.routine_at(target) not in (None, name))   # a call, a jump, a pea or a vector
        if CALL.match(a[3]) and CALL.match(b[3]) and (a[3] != b[3] or a[2] != b[2]) and \
                transfer_kind(a[3]) == transfer_kind(b[3]):                # jsr x.l / bsr.b x: the targets
            if len(held_a) != 1 or len(held_b) != 1 or \
                    not pairs(next(iter(held_a.values()))[1], next(iter(held_b.values()))[1], where):
                return where
            continue
        if a[2] != b[2] or a[3] != b[3] or held_a.keys() != held_b.keys():
            return where
        covered = set()
        for offset, (length, target_a) in held_a.items():
            if held_b[offset][0] != length or not pairs(target_a, held_b[offset][1], where):
                return where
            covered.update(range(offset, offset + length))
        bytes_a, bytes_b = first.bytes_at(a[1], a[2]), second.bytes_at(b[1], b[2])
        if any(x != y and i not in covered for i, (x, y) in enumerate(zip(bytes_a, bytes_b))):
            return where
    if len(body_a) != len(body_b):
        return f"{name}: {len(body_a)} lines against {len(body_b)}"
    return None


def transfer_kind(mnemonic):
    """'call' for jsr / bsr, 'jump' for jmp: a call turned into a tail jump is a different routine"""
    return 'call' if mnemonic.split('.')[0] in RETURNS else 'jump'


def own_lines(program, body):
    """the routine's lines without the data Ghidra appended after its last instruction that nothing in it points
    into (the next, unnamed block: another routine's bytes, the data segment)"""
    reached = {target for line in body if line[0] == 'insn' for _, target in held_addresses(program, line).values()}
    while body and body[-1][0] == 'data' and not any(body[-1][1] <= r < body[-1][1] + body[-1][2] for r in reached):
        body = body[:-1]
    return body


def same_data(first, second, address_a, address_b, length, pairing, routine, where):
    """data inside a routine: equal bytes, a relocated long differing only as a target pair"""
    bytes_a, bytes_b = first.bytes_at(address_a, length), second.bytes_at(address_b, length)
    offset = 0
    while offset < length:
        long_a, long_b = first.fixed_long(address_a + offset), second.fixed_long(address_b + offset)
        if (long_a is None) != (long_b is None):
            return False
        if long_a is not None:
            pairing.pair(long_a, long_b, routine, where)
            offset += 4
        elif bytes_a[offset] != bytes_b[offset]:
            return False
        else:
            offset += 1
    return True


def callee_differs(name, calls, verdicts, seen):
    """the routines `name` reaches through its calls whose bodies differ (or that only one program has)"""
    found = set()
    for callee in calls.get(name, ()):
        if callee in seen:
            continue
        seen.add(callee)
        if callee not in verdicts or verdicts[callee] is not None:
            found.add(callee)
        else:
            found |= callee_differs(callee, calls, verdicts, seen)
    return found


def main():
    if len(sys.argv) < 7:
        print(__doc__.split('\n\n')[1])
        return 1
    first = Program(sys.argv[1], sys.argv[2], int(sys.argv[3], 0))
    second = Program(sys.argv[4], sys.argv[5], int(sys.argv[6], 0))
    wanted = sys.argv[7:] or sorted(set(first.routines) & set(second.routines))
    pairing = Pairing()
    shared = sorted(set(first.routines) & set(second.routines))
    verdicts, calls = {}, {}
    for name in shared:                          # every shared routine, so a callee's verdict is known
        calls[name] = set()
        verdicts[name] = compare(first, second, name, pairing, calls[name])
    while True:                                  # a routine found to differ stops voting; judge again
        voters = {name for name, verdict in verdicts.items() if verdict is None}
        clashes = {name: why for name, why in pairing.conflicts(first, second, voters).items() if name in voters}
        if not clashes:
            break
        for name, why in clashes.items():
            verdicts[name] = f"a target pair that does not hold: {why[0]}" + (f" (+{len(why) - 1} more)" if why[1:] else "")
    for name in wanted:
        if name not in verdicts:
            print(f"{name}: not in both listings")
        elif verdicts[name] is not None:
            print(f"{name}: differs at {verdicts[name]}")
        else:
            differing = sorted(callee_differs(name, calls, verdicts, set()))
            print(f"{name}: same" + (f" -- but it calls {', '.join(differing)}, which differ" if differing else ""))
    return 0


if __name__ == '__main__':
    sys.exit(main())
