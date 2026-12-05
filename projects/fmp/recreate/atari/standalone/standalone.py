#!/usr/bin/env python3
"""Build FULL.PRG from the C alone: no byte of the original program's code, and no read of the original file.

    python3 atari/standalone/standalone.py             # -> build/standalone/FULL.PRG (+ standalone.elf, .map)
    python3 atari/standalone/standalone.py --out X.PRG

WHAT GOES IN. The verified C (src/, every catalog source, compiled exactly as the splice compiles it), the splice's
target files (runtime.c, sched_target.c, hw_target.c, tos_trap.S) and its generated stubs, and two committed files
extract_data.py wrote once from the original: data.S (the program's data, the blocks the C refers to) and
shadowed.txt (which stubs load the inherited registers). Nothing else: the build does not open bin/FULL.PRG.

THE LAYOUT keeps every address the C holds. The C reaches the program's data through FMP_ADDR (include/addrs.h):
Ghidra addresses, relocated against fmp_ghidra_zero exactly as in the splice. So the link lays the program out as
the original was laid out -- a window from $10000 to $2BB50 -- and puts in it only what is not the original's code:

  * each data block of data.S at its own address;
  * at each spliced function's entry, `jmp <its stub>`: the entry addresses the C hands out (the vectors it
    installs, the routines it Supexec's) and the ones test_splice.py enters by;
  * at timer_a_idle_irq ($24B00), an `rte` of its own (RTE_ENTRIES): the Timer A vector between sounds; at
    copy_protection_check_sv ($260A8), a `bra.w` of its own to the body's entry (TRAMPOLINES);
  * the few bytes the C writes into what was the original's self-modifying code (SINKS): storage, zeros;
  * everywhere else below $28E70 (the original's TEXT) the word ILLEGAL ($4AFC): code that is gone, which traps if
    anything ever jumps there; from $28E70 (the original's DATA, its BSS, the undeclared globals) zeros.

The compiled C and the stubs follow from $2BB50, linked from the same objects in the same order as the splice's,
so they are the same bytes at the same addresses. What the C holds that is neither data, an entry nor a sink is
listed in TOKENS (an address compared, never followed); check_references fails the build on anything else.

The result is the spliced FULL.PRG with every byte of the original's code, and every data byte nothing refers to,
replaced by fill. test_standalone.py checks exactly that against the splice when both are built; test_splice.py runs
the standalone program against the original (`make standalone`).
"""
import argparse
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import splice                                    # noqa: E402  the compiler flags, the stubs, the ELF and PRG writers
from prg_relayout import encode_reloc_table      # noqa: E402

BUILD = splice.RECREATE / "build" / "standalone"
DATA_S = HERE / "data.S"
SHADOWED_TXT = HERE / "shadowed.txt"
SECTION = ".prg"
WINDOW = splice.GHIDRA_TEXT                      # the program's first address, the original's (make_fixups counts on it)
CODE_END = 0x28e70                               # the original's TEXT ended here and its DATA began
BSS_START = 0x2a8d0                              # the original's 4-byte BSS, then the globals it never declared...
WINDOW_END = splice.SPLICE_BASE                  # ...end here, and the C follows
ILLEGAL = 0x4afc
CODE_FILL = f"0x{ILLEGAL:04x}{ILLEGAL:04x}"
RTE = 0x4e73
RTE_ENTRIES = {0x24b00: "timer_a_idle_irq"}
# {entry: (target entry, why)}: an entry with no room for a jmp, which the window gives a 4-byte bra.w of its own
TRAMPOLINES = {
    0x260a8: (0x262dc, "copy_protection_check_sv, which game_main Supexec's: the protection's header follows at "
                       "$260AC, so a bra.w to the body's entry, as the original's"),
}
# {address: (bytes, why)}: what the C writes inside the original's code. Nothing reads it back.
SINKS = {
    0x27cc8: (14, "draw_line's up-steep plotting loop: the colour's four instructions copied over it (gfx.c)"),
    0x27d04: (14, "...down-steep"),
    0x27d46: (14, "...up-flat"),
    0x27d80: (14, "...down-flat"),
    0x27f6d: (1, "draw_hline's bra.s displacement, the span's branch patched in (gfx.c fill_spans)"),
    0x287bd: (1, "fill_rect's bra.s displacement, likewise"),
}
# {address: why}: an address the C or the data holds inside the original's code that nothing jumps to or reads
TOKENS = {
    0x269c0: "ikbd_joystick0_packet: the IKBD handler table's entry, compared by acia_interrupt's C (ikbd.c)",
    0x269c8: "ikbd_joystick1_packet, likewise",
    0x269f0: "ikbd_ignore_packet, likewise",
    0x269f2: "ikbd_mouse_packet, likewise",
    0x25fc4: "halt_reset_computer's `bra.s *` (HALT_PC, scores.h): a stop the C rings for the harness, then hangs",
}
# {value: why}: what the C holds against fmp_ghidra_zero outside the window
OUTSIDE = {
    0: "fmp_ghidra_zero itself: GCC loads the base once and adds the Ghidra address apart (splice.build_prg)",
    splice.FMP_A4: "crt0_set_a4's small-data base (crt0.c), a value no C dereferences",
}


def shadowed():
    return {int(line, 16) for line in SHADOWED_TXT.read_text().splitlines() if line and not line.startswith("#")}


def window_source():
    """GNU as source for the window's own code and storage, each piece in a section the link places by address"""
    lines = ["| Generated by atari/standalone/standalone.py: the entries' jmps, the idle rte, the sinks."]
    for function in splice.SPLICES:
        lines += [f"\t.section .fmp.entry.{function.entry:05x},\"ax\",@progbits", f"fmp_entry_{function.entry:05x}:",
                  f"\tjmp ({splice.stub_symbol(function)}).l\t| {function.name}"]
    for address, (target, why) in TRAMPOLINES.items():
        lines += [f"\t.section .fmp.entry.{address:05x},\"ax\",@progbits", f"\tbra.w fmp_entry_{target:05x}\t| {why}"]
    for address, name in RTE_ENTRIES.items():
        lines += [f"\t.section .fmp.entry.{address:05x},\"ax\",@progbits", f"\trte\t\t| {name}"]
    for address, (length, why) in SINKS.items():
        lines += [f"\t.section .fmp.sink.{address:05x},\"aw\",@progbits", f"\t.space {length}\t\t| {why}"]
    return "\n".join(lines) + "\n"


def placed_sections(data_starts):
    """[(address, section)] in address order: the window's pieces"""
    pieces = [(f.entry, f".fmp.entry.{f.entry:05x}") for f in splice.SPLICES]
    pieces += [(a, f".fmp.entry.{a:05x}") for a in [*RTE_ENTRIES, *TRAMPOLINES]]
    pieces += [(a, f".fmp.sink.{a:05x}") for a in SINKS]
    pieces += [(a, f".fmp.data.{a:05x}") for a in data_starts]
    return sorted(pieces)


def linker_script(data_starts):
    lines = ["/* Generated by atari/standalone/standalone.py. One output section from the original's base: the window",
             "   (its pieces at their original addresses, ILLEGAL in the original's code, zeros in its data), then the",
             "   compiled C as the splice links it. -q keeps the relocations for the GEMDOS fixups. An overlap between",
             "   two pieces stops the link: the location counter cannot move backwards. */",
             "fmp_ghidra_zero = 0;", "SECTIONS", "{", f"  . = {WINDOW:#x};", f"  {SECTION} :", "  {",
             f"    FILL({CODE_FILL})"]
    zeros = False
    for address, section in placed_sections(data_starts):
        if address >= CODE_END and not zeros:
            lines += [f"    . = {CODE_END - WINDOW:#x};", "    FILL(0x00000000)"]
            zeros = True
        lines += [f"    . = {address - WINDOW:#x};", f"    KEEP(*({section}))"]
    if not zeros:
        lines += [f"    . = {CODE_END - WINDOW:#x};", "    FILL(0x00000000)"]
    lines += [f"    . = {WINDOW_END - WINDOW:#x};",
              "    KEEP(*stubs.o(.text)) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON)", "  }",
              "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.debug*) }", "}"]
    return "\n".join(lines) + "\n"


def data_starts_of(data_s):
    """data.S's block addresses, from its section names (the linker script is written before data.o exists)"""
    return sorted(int(m, 16) for m in re.findall(r"\.section \.fmp\.data\.([0-9a-f]+),", data_s.read_text()))


def compile_and_link(build):
    build.mkdir(parents=True, exist_ok=True)
    (build / "stubs.S").write_text(splice.stub_source(splice.SPLICES, shadowed()))
    (build / "window.S").write_text(window_source())
    (build / "standalone.ld").write_text(linker_script(data_starts_of(DATA_S)))
    objects = []
    for source in [*splice.C_SOURCES, *splice.TARGET_SOURCES, build / "stubs.S", build / "window.S", DATA_S]:
        obj = build / (source.stem + ".o")
        splice.run([splice.CROSS + "gcc", *splice.CFLAGS, "-c", source, "-o", obj])
        objects.append(obj)
    elf = build / "standalone.elf"
    splice.run([splice.CROSS + "ld", "-q", "-nostdlib", "--gc-sections", "-T", build / "standalone.ld",
                "-Map", build / "standalone.map", "-o", elf, *objects])
    return elf


def section_extents(objects):
    """{section name: (address, size)} of the window's pieces, from the objects that hold them (window.o, data.o):
    each piece's address is in its name, and the link put it there (linker_script)"""
    found = {}
    for path in objects:
        for name, header in splice.elf_sections(path)[1]:
            if name.startswith((".fmp.entry.", ".fmp.sink.", ".fmp.data.")):
                found[name] = (int(name.rsplit(".", 1)[1], 16), header[5])
    return found


def window_objects(build=BUILD):
    return [build / "window.o", build / "data.o"]


def check_references(blob, relocations, extents):
    """Every address the C or the data holds against fmp_ghidra_zero must be something the window has: [problems]"""
    data = [(a, a + n) for name, (a, n) in extents.items() if name.startswith(".fmp.data.")]
    sinks = [(a, a + n) for a, (n, _) in SINKS.items()]
    entries = {f.entry for f in splice.SPLICES} | set(RTE_ENTRIES) | set(TRAMPOLINES)
    problems = []
    for address, kind, symbol in relocations:
        if kind != splice.R_68K_32 or symbol != splice.ADDRESS_BASE_SYMBOL:
            continue
        value, = struct.unpack_from(">I", blob, address - WINDOW)
        if value in OUTSIDE or value in entries or value in TOKENS:
            continue
        if any(lo <= value <= hi for lo, hi in data) or any(lo <= value < hi for lo, hi in sinks):
            continue                             # a block's end is its buffer's end pointer: no byte of it read
        if BSS_START <= value < WINDOW_END:      # the globals: zeros at the start, as TOS clears a BSS
            continue
        problems.append(f"${value:05X} (held at ${address:05X}) is not data, an entry, a sink or a token: "
                        f"rerun extract_data.py if the C refers to new data")
    return problems


def build_prg(elf):
    base, blob, relocations, symbols = splice.read_elf(elf, SECTION)
    if base != WINDOW:
        raise SystemExit(f"the link put {SECTION} at {base:#x}, not {WINDOW:#x}")
    problems = check_references(blob, relocations, section_extents(window_objects(elf.parent)))
    if problems:
        raise SystemExit("addresses the window does not have:\n  " + "\n  ".join(problems))
    body = bytearray(blob)
    fixups = splice.make_fixups(body, relocations, WINDOW + len(body))      # the window starts at GHIDRA_TEXT
    text = CODE_END - WINDOW
    header = splice.PRG_HEADER.pack(splice.PRG_MAGIC, text, len(body) - text, 0, 0, 0, splice.PRG_FLAGS, 0)
    return header + bytes(body) + encode_reloc_table(sorted(fixups)), fixups, len(blob) - (WINDOW_END - WINDOW)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out", type=Path, help="the program (default: FULL.PRG in the build directory)")
    parser.add_argument("--build", type=Path, default=BUILD, help="where the objects, the ELF and the map go")
    parser.add_argument("--define", action="append", default=[], metavar="NAME=VALUE",
                        help="a build-time switch for the C (atari/splice/README.md: FMP_SKIP_COPY_PROTECTION=1)")
    options = parser.parse_args()
    splice.CFLAGS.extend(f"-D{define}" for define in options.define)
    out = options.out or options.build / "FULL.PRG"
    elf = compile_and_link(options.build)
    image, fixups, c_bytes = build_prg(elf)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(image)
    extents = section_extents(window_objects(elf.parent))
    data = sum(n for name, (_, n) in extents.items() if name.startswith(".fmp.data."))
    print(f"{out}: {len(image)} B: window ${WINDOW:X}..${WINDOW_END:X} ({data} B of data, "
          f"{len(splice.SPLICES)} entries), the stubs and C {c_bytes} B; {len(fixups)} fixups")


if __name__ == "__main__":
    main()
