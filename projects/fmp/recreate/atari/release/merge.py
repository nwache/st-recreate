"""The release's one assembly: every source's, joined, so the assembler sees the whole program at once.

Linked object by object, a call to another file is always `jsr sym.l` (6 bytes, a GEMDOS fixup). In one file, with no global
symbol the assembler must leave to a linker, `jbsr` becomes `bsr.w` wherever the callee is within 32 KB: 2 bytes less and 2
cycles faster a call. GCC's instructions are otherwise untouched: each source is compiled on its own, as for the pinned
builds, and only the joining is done here.

  * GCC's .L labels get their file's name in front, and so does a static whose name another file has too;
  * a section per function and per object (-ffunction-sections, -fdata-sections) is one PIECE; the pieces the program reaches from
    its entry are kept (what --gc-sections did), in the order: the entry, the code only the start runs (START_ONLY), the
    code, the read-only data, the data, the BSS;
  * THE START'S CODE lies between fmp_start_only and fmp_start_only_end, whose memory the game takes over once the menu is
    left (include/start_memory.h): START_ONLY's functions and what only they reach in START_SOURCES. The build refuses a
    reference to a START_ONLY function from anywhere but its one caller: anything else could run it after its memory is gone.
"""
import re
from collections import Counter
from dataclasses import dataclass, field

START_SOURCES = ("emblem", "desktop")            # only their pieces may go: no interrupt handler, no callback kept
START_ONLY = {"emblem_editor": "main_menu", "desktop_enter": "fmp_main"}   # each with its only caller
START_MARKS = ("fmp_start_only", "fmp_start_only_end")
ENTRY = ".text.entry"
NAME = r"[A-Za-z_][\w.]*"
SECTION = re.compile(r"^\s*\.section\s+([\w.$]+).*$|^\s*(\.text|\.data|\.bss)\s*$")
LABEL = re.compile(rf"^({NAME}|\.L\w+):")
COMMON = re.compile(rf"^\s*\.(?:comm|lcomm)\s+({NAME})")
ALIAS = re.compile(rf"^\s*\.set\s+({NAME})\s*,\s*({NAME})\s*$")   # GCC's, for two functions of the same code
MACRO = re.compile(r"^\s*\.macro\s+(\w+)\s*(.*)$")
GLOBAL = re.compile(rf"^\s*\.globl\s+({NAME})\s*$")
WORD = re.compile(r"(?<![\w.%$])(?:\.L\w+|[A-Za-z_]\w*(?:\.(?!l\b|w\b|b\b)\w+)*)")
CALL = re.compile(rf"^(\s*)(jsr|jmp)\s+\(?({NAME}?)\)?(?:\.l)?\s*$")
TEXT = re.compile(r"^\s*\.(?:ascii|asciz|string)\b")   # its operand is no code: a name in it is none
RELAXED = {"jsr": "jbsr", "jmp": "jra"}
KINDS = (".text", ".rodata", ".data", ".bss")
DROPPED = (".comment", ".note")
LINE_BYTES, BRANCH_REACH = 3.7, 32768            # a line of GCC's assembly, on average; bsr.w's displacement


class MergeError(Exception):
    """an assembly this joining does not know how to keep right"""


@dataclass
class Piece:
    source: str
    section: str
    lines: list = field(default_factory=list)
    defines: set = field(default_factory=set)
    uses: set = field(default_factory=set)

    def kind(self):
        return next((kind for kind in KINDS if self.section == kind or self.section.startswith(kind + ".")), None)


def macros_expanded(text):
    """a .S file's macros written out (their labels and sections must be seen here); arguments by position alone"""
    macros, out, lines = {}, [], iter(text.splitlines())
    for line in lines:
        start = MACRO.match(line)
        words = line.split(None, 1)
        if start:
            body = []
            for inner in lines:
                if inner.strip() == ".endm":
                    break
                body.append(inner)
            macros[start[1]] = [name.strip() for name in start[2].split(",")], body
        elif words and words[0] in macros:
            names, body = macros[words[0]]
            values = dict(zip(names, (value.strip() for value in words[1].split(",")), strict=True))
            out += [re.sub(r"\\(\w+)", lambda m: values[m[1]], inner) for inner in body]
        else:
            out.append(line)
    return "\n".join(out)


def aliases_labelled(text):
    """`.set name,other`: a second label at the other's"""
    lines = text.splitlines()
    others = {}
    for name, other in (m.groups() for m in map(ALIAS.match, lines) if m):
        others.setdefault(other, []).append(name)
    out = []
    for line in lines:
        if ALIAS.match(line):
            continue
        out.append(line)
        label = LABEL.match(line)
        out += [f"{name}:" for name in others.pop(label[1], [])] if label else []
    if others:
        raise MergeError(f"aliases of names the file does not define: {others}")
    return "\n".join(out)


def names_of(text):
    """(the names a file defines, those of them other files see)"""
    lines = text.splitlines()
    return {m[1] for m in map(LABEL.match, lines) if m}, {m[1] for m in map(GLOBAL.match, lines) if m}


def pieces_of(source, text, private):
    """one file's assembly cut into its sections, the names in `private` made its own"""
    lines = text.splitlines()

    def unique(match):
        name = match[0]
        if name not in private:
            return name
        return f".L{source}_{name[2:]}" if name.startswith(".L") else f"{source}__{name}"
    pieces, now, by_section = [], None, {}
    for line in lines:
        if line.lstrip().startswith(("#", "|")) or GLOBAL.match(line) or re.match(r"\s*\.(file|local|ident|type|size)\b", line):
            continue
        section = SECTION.match(line)
        if section:
            name = section[1] or section[2]
            now = by_section.get(name)
            if now is None:
                now = by_section[name] = Piece(source, name)
                pieces.append(now)
            continue
        if re.match(r"\s*\.(previous|pushsection|popsection|subsection|weak|set|equ)\b", line):
            raise MergeError(f"{source}: {line.strip()}")
        if COMMON.match(line):
            raise MergeError(f"{source}: a common symbol ({line.strip()}): -fno-common")
        if now is None:
            if line.strip() and line.strip() != "#NO_APP":
                now = by_section[".text"] = Piece(source, ".text")
                pieces.append(now)
            else:
                continue
        now.lines.append(line if TEXT.match(line) else WORD.sub(unique, line))
    for piece in pieces:
        for index, line in enumerate(piece.lines):
            if TEXT.match(line):
                continue
            label = LABEL.match(line)
            if label:
                piece.defines.add(label[1])
            piece.uses.update(WORD.findall(line))
            call = CALL.match(line)
            if call:
                piece.lines[index] = f"{call[1]}{RELAXED[call[2]]} {call[3]}"
    return pieces


def reached(roots, owner, barred=()):
    """the pieces used, directly or not, from the pieces `roots`; not through those that define a name in `barred`"""
    seen, todo = [], list(roots)
    marked = {id(piece) for piece in roots}
    while todo:
        piece = todo.pop()
        seen.append(piece)
        for name in piece.uses:
            used = owner.get(name)
            if used is not None and id(used) not in marked and name not in barred:
                marked.add(id(used))
                todo.append(used)
    return seen


def start_only(kept, owner, entry):
    """the pieces of START_SOURCES that nothing but START_ONLY's functions reach; refuses another caller of those"""
    for name, caller in START_ONLY.items():
        callers = {definition for piece in kept if name in piece.uses and piece is not owner[name]
                   for definition in piece.defines if not definition.startswith(".L")}
        if caller not in callers or any(owner[c] is not owner[caller] for c in callers):
            raise MergeError(f"{name} runs from {sorted(callers)}, not from {caller} alone: its memory is reused after the menu")
    later = {id(piece) for piece in reached([entry], owner, START_ONLY)}
    return [piece for piece in kept if id(piece) not in later and piece.source in START_SOURCES
            and piece.kind() in (".text", ".rodata")]


def nearest_callers(pieces, owner):
    """the code's order: whole files, moved one at a time while that brings more calls within `bsr.w`'s reach (each file
    taken as a point, its length told by its lines: an estimate, the assembler decides each call)"""
    lengths, calls = Counter(), Counter()
    for piece in pieces:
        lengths[piece.source] += len(piece.lines) * LINE_BYTES
        for line in piece.lines:
            name = line.split()[-1] if line.lstrip().startswith("jbsr") else None
            if name in owner and owner[name].source != piece.source:
                calls[piece.source, owner[name].source] += 1

    def reachable(order):
        middle, at = {}, 0
        for source in order:
            middle[source] = at + lengths[source] / 2
            at += lengths[source]
        return sum(count for (caller, callee), count in calls.items()
                   if callee in middle and abs(middle[caller] - middle[callee]) < BRANCH_REACH)
    order = list(lengths)
    best, improved = reachable(order), True
    while improved:
        improved = False
        for source in list(order):
            others = [other for other in order if other != source]
            tried = [others[:place] + [source] + others[place:] for place in range(len(order))]
            scores = [reachable(candidate) for candidate in tried]
            if max(scores) > best:
                best, order, improved = max(scores), tried[scores.index(max(scores))], True
    place = {source: index for index, source in enumerate(order)}
    return sorted(pieces, key=lambda piece: place[piece.source])


def merge(files, roots=()):
    """the program's assembly from {source name: assembly}: the entry's file among them; `roots`: more functions to keep"""
    files = {source: aliases_labelled(macros_expanded(text)) for source, text in files.items()}
    names = {source: names_of(text) for source, text in files.items()}
    times = Counter(name for defined, _ in names.values() for name in defined)
    pieces = [piece for source, text in files.items()
              for piece in pieces_of(source, text, {name for name in names[source][0] - names[source][1]
                                                    if name.startswith(".L") or times[name] > 1})
              if not piece.section.startswith(DROPPED)]
    owner = {}
    for piece in pieces:
        if piece.kind() is None:
            raise MergeError(f"{piece.source}: section {piece.section}")
        for name in piece.defines:
            if name in owner:
                raise MergeError(f"{name}: in {owner[name].source} and in {piece.source}")
            owner[name] = piece
    entry = next(piece for piece in pieces if piece.section == ENTRY)
    kept_ids = {id(piece) for piece in reached([entry, *(owner[root] for root in roots)], owner)}
    kept = [piece for piece in pieces if id(piece) in kept_ids]
    start = start_only(kept, owner, entry) if all(name in owner and id(owner[name]) in kept_ids for name in START_ONLY) else []
    in_start = {id(piece) for piece in start}
    out = []

    def put(section, chosen):
        out.append(f"\t.section {section}")
        for piece in chosen:
            out.extend(["\t.even"] if section.startswith(".text") else [])
            out.extend(piece.lines)
    put('.text,"ax",@progbits', [entry])
    out += ["\t.even", f"{START_MARKS[0]}:"]
    put('.text,"ax",@progbits', start)
    out += ["\t.even", f"{START_MARKS[1]}:"]
    for kind, flags in ((".text", '"ax",@progbits'), (".rodata", '"a",@progbits'), (".data", '"aw",@progbits'), (".bss", '"aw",@nobits')):
        chosen = [piece for piece in kept if piece.kind() == kind and piece is not entry and id(piece) not in in_start]
        put(f"{kind},{flags}", nearest_callers(chosen, owner) if kind == ".text" else chosen)
    return "\n".join(out) + "\n"
