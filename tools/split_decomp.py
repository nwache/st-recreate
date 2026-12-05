#!/usr/bin/env python3
"""Split a Ghidra `decomp.c` export into one `.c` + `.h` per module.

    python3 tools/split_decomp.py <decomp.c> <modules.txt> <out_dir> [names.txt]

A C compiler emits each source file as one contiguous run of functions and the linker
concatenates them, so the original files are address RANGES of the image. `modules.txt`
writes those ranges down, one module start per line (the module runs up to the next start):

    # start    module     description
    0x10000    crt0       C runtime start-up, argument parsing
    0x1013a    game       main, the game loop and the turn sequence

Output, rewritten from scratch on every run:
  <module>.c     the module's functions in address order, preceded by `#include`s of its own
                 header and of every module header whose functions it calls
  <module>.h     include guard + one prototype per function, address in a trailing comment
  globals.h      `extern` for each `var` in names.txt (when given), type unknown to the splitter
  ghidra_types.h typedefs for Ghidra's undefinedN / byte / word / dword so the files read as C

The bodies are decompiler output, not compilable source: the split is for READING. Functions
before the first module start go to module `unassigned`.
"""
import re
import sys
from bisect import bisect_right
from pathlib import Path

SEPARATOR = "// " + "-" * 63
HEADER_RE = re.compile(r"^// (\S+) @ ([0-9a-fA-F]+)$")
IDENT_RE = re.compile(r"\b[A-Za-z_]\w*\b")
UNASSIGNED = "unassigned"

GHIDRA_TYPES = """\
/* Ghidra's decompiler types, so the split files read as C. Sizes are the 68000's. */
#ifndef GHIDRA_TYPES_H
#define GHIDRA_TYPES_H
typedef unsigned char  undefined;
typedef unsigned char  undefined1;
typedef unsigned short undefined2;
typedef unsigned long  undefined4;
typedef unsigned char  byte;
typedef unsigned short word;
typedef unsigned long  dword;
typedef unsigned char  uchar;
typedef unsigned short ushort;
typedef unsigned long  ulong;
typedef unsigned int   uint;
typedef unsigned char  bool;
#endif
"""


def parse_modules(path):
    """Returns [(start, module, description)] sorted by start."""
    mods = []
    for line in Path(path).read_text().splitlines():
        if line[:1].isspace():
            continue                        # a note line (parse_module_notes)
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split(None, 2)
        mods.append((int(parts[0], 16), parts[1], parts[2] if len(parts) > 2 else ""))
    mods.sort()
    return mods


def parse_module_notes(path):
    """Returns {module: [note lines]}: the indented lines under each module line, verbatim."""
    notes, current = {}, None
    for line in Path(path).read_text().splitlines():
        if line[:1].isspace():
            if current and line.strip():
                notes.setdefault(current, []).append(line.strip())
            continue
        code = line.split("#", 1)[0].strip()
        current = code.split()[1] if code else current
    return notes


def parse_functions(path):
    """Returns [(addr, name, text)] for each function block of the export, in file order."""
    funcs = []
    lines = Path(path).read_text().splitlines()
    i = 0
    while i < len(lines):
        if lines[i] == SEPARATOR and i + 1 < len(lines):
            m = HEADER_RE.match(lines[i + 1])
            if m:
                j = i + 2
                while j < len(lines) and lines[j] != SEPARATOR:
                    j += 1
                funcs.append((int(m.group(2), 16), m.group(1), "\n".join(lines[i + 1:j]).rstrip() + "\n"))
                i = j
                continue
        i += 1
    return funcs


def signature(text):
    """The C declaration before the body's `{`, comments dropped, joined onto one line; None if absent."""
    out = []
    in_comment = False
    for line in text.splitlines()[1:]:
        if line == "{":
            return " ".join(out) if out else None
        s = line.strip()
        while s:
            if in_comment:
                end = s.find("*/")
                if end < 0:
                    s = ""
                else:
                    s, in_comment = s[end + 2:].strip(), False
            elif s.startswith("/*"):
                s, in_comment = s[2:], True
            elif s.startswith("//"):
                s = ""
            else:
                out.append(s)
                s = ""
    return None


def parse_vars(path):
    """Returns [(addr, name)] for each `var` directive of a names.txt."""
    out = []
    for line in Path(path).read_text().splitlines():
        parts = line.split("#", 1)[0].split()
        if len(parts) >= 3 and parts[0] == "var":
            out.append((int(parts[1], 16), parts[2]))
    return out


def split(decomp, modules_txt, out_dir, names_txt=None):
    mods = parse_modules(modules_txt)
    starts = [m[0] for m in mods]
    desc = {m[1]: m[2] for m in mods}
    notes = parse_module_notes(modules_txt)
    funcs = parse_functions(decomp)

    by_module = {}
    owner = {}                              # function name -> module
    for addr, name, text in funcs:
        k = bisect_right(starts, addr) - 1
        mod = mods[k][1] if k >= 0 else UNASSIGNED
        by_module.setdefault(mod, []).append((addr, name, text))
        owner[name] = mod

    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    for old in list(out.glob("*.c")) + list(out.glob("*.h")):
        old.unlink()
    (out / "ghidra_types.h").write_text(GHIDRA_TYPES)

    if names_txt:
        g = ["/* Globals named in names.txt; the decompiler's types are not carried over. */",
             "#ifndef GLOBALS_H", "#define GLOBALS_H"]
        g += [f"extern undefined4 {name};  /* 0x{addr:x} */" for addr, name in parse_vars(names_txt)]
        g.append("#endif")
        (out / "globals.h").write_text("\n".join(g) + "\n")

    for mod, fs in by_module.items():
        lo, hi = fs[0][0], fs[-1][0]
        title = f"/* {mod} — {desc[mod]} */" if desc.get(mod) else f"/* {mod} */"
        span = f"/* {len(fs)} functions, 0x{lo:x}..0x{hi:x} */"

        guard = re.sub(r"\W", "_", mod).upper() + "_H"
        h = [title, span, f"#ifndef {guard}", f"#define {guard}", ""]
        for addr, name, text in fs:
            sig = signature(text)
            h.append(f"{sig};  /* 0x{addr:x} */" if sig else f"/* {name} @ 0x{addr:x}: no signature */")
        h += ["", "#endif"]
        (out / f"{mod}.h").write_text("\n".join(h) + "\n")

        used = set()
        for _, _, text in fs:
            used.update(owner[t] for t in IDENT_RE.findall(text) if t in owner)
        includes = ['#include "ghidra_types.h"']
        if names_txt:
            includes.append('#include "globals.h"')
        includes.append(f'#include "{mod}.h"')
        includes += [f'#include "{m}.h"' for m in sorted(used - {mod})]
        note = ["/*"] + [f" * {n}" for n in notes[mod]] + [" */", ""] if mod in notes else []
        body = [title, span, ""] + note + includes + [""]
        for _, _, text in fs:
            body += [SEPARATOR, text]
        (out / f"{mod}.c").write_text("\n".join(body))

    return {m: len(fs) for m, fs in by_module.items()}


def main(argv):
    if len(argv) not in (4, 5):
        print(__doc__)
        return 2
    counts = split(*argv[1:])
    print(f"split {sum(counts.values())} functions into {len(counts)} modules: "
          + ", ".join(f"{m} {n}" for m, n in counts.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
