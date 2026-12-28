#!/usr/bin/env python3
"""Build a drop-in FULL.PRG: the original program with its verified functions replaced by the C.

    python3 atari/splice/splice.py                # -> build/splice/FULL.PRG (+ splice.map)
    python3 atari/splice/splice.py --out X.PRG    # somewhere else
    python3 atari/splice/splice.py --build DIR --source src/x.c=DIR/x.c --include DIR/include
                                                  # a variant: the kit's target mutants (project.toml [batch.target])

THE SPLICE. The original's TEXT and DATA are kept byte for byte, so every address, the a4 data base and
every routine not yet reconstructed are the original's own. What changes:

  1. DATA grows over the globals the header never declared. The program's 4-byte BSS ends at
     $2A8D4, but its C globals run on to $2BB50 (screen_back_alloc, the highest, is a long at
     $2BB4C; measured over every n(a4) access in the TEXT): they live in the bottom of the 0x2100
     bytes crt0 keeps above the BSS for its stack. Those bytes become explicit zeros in DATA. crt0
     keeps basepage + 0x2100 above the program (0x2000 above its end, the basepage being 0x100), so
     the stack stays above the new end too, and no longer shares its bytes with the globals.
  2. The compiled C and its stubs follow, from SPLICE_BASE ($2BB50).
  3. Each replaced function's first six bytes become `jmp <its stub>`. The rest of the original body
     stays in the file, dead.
  4. The relocation table gains a fixup for each of those jumps and for every absolute longword in
     the compiled code. GEMDOS relocates the new code like the old.

THE C IS THE VERIFIED SOURCE, compiled unchanged with -DFMP_PINNED: native C with real pointers, its data pinned at
the original's addresses (include/fmp_at.h), and the few original addresses it still names -- the routines it hands
out, the font -- through include/addrs.h, which turns them into references to `fmp_ghidra_zero` (0 in the link). The
link puts the code at its Ghidra address, so every absolute longword it holds is a Ghidra address, exactly like the
original's own pointers, and becomes a fixup the same way (file value = address - $10000). atari/release/ links the same
C without -DFMP_PINNED, as an ordinary program.

THE STUBS bridge the calling conventions. The original (16-bit int C) passes words as 2 stack bytes
and longs as 4; GCC passes every argument as 4 bytes. A stub pushes the arguments widened, calls the C, pops.
Both compilers save d2-d7/a2-a6 (udivmod32 saves d2/d3; the original's functions save d4-d7/a2-a5 with movem); the
stub also keeps d1/a0/a1 (SAVED_SCRATCH_REGISTERS, below).

THE ENTRY need not open with `link a5` (a hand-written leaf rarely does): it must start a names.txt
function at least six bytes long, with no branch from outside the function into the six bytes
(callsites.entry_problems). An original fixup under them (an opening `move.w $abs.l,d0`) is dropped: it
relocated bytes that are dead once the entry jumps away, and would corrupt the jmp's operand.

THE EDITOR (FMP_SPLICE_TARGET=emblemes, atari/splice/target.py): the same build from EMBLEMES.TOS, with the editor's
catalog (emblemes/catalog.py) and every source in src/ (its C calls the game's library C; --gc-sections keeps what it
reaches). The C's FULL.PRG addresses move through the profile's address map: a pinned definition to the global of the
same name in emblemes/names.txt, or the same offset in a routine both share (its bytes checked there as above), else
discarded so the link refuses what reaches it; an address the C names to the same name only. EMB_AT pins the
editor's own globals at their EMBLEMES.TOS address. The undeclared globals end at $15760 there, and original code
keeps running (only the editor's rows are spliced), so reach.py's proof is FULL.PRG's alone.

What is verified HERE is static: the new file against the original, byte by byte and fixup by fixup
(`verify`). The program running on an ST is atari/splice/smoke.py's job.
"""
import argparse
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parents[1]
PROJECT = RECREATE.parent
TOOLS = PROJECT.parents[1] / "tools"
KIT_INCLUDE = TOOLS / "recreate_kit" / "include"
sys.path.insert(0, str(TOOLS))
import prg                                   # noqa: E402  the one PRG header / relocation parser
from prg_relayout import encode_reloc_table      # noqa: E402  ...and its inverse
sys.path.insert(0, str(RECREATE))
sys.path.insert(0, str(HERE))
from target import PROFILE                       # noqa: E402  FULL.PRG or EMBLEMES.TOS (FMP_SPLICE_TARGET); first,
import catalog                                   # noqa: E402  so this is the program's catalog
import callsites                                 # noqa: E402  can its callers live with GCC code?
ORIGINAL_PRG = PROFILE.original
NAMES = PROFILE.names
BUILD = PROFILE.build
ADDRESS_MAP = PROFILE.address_map()              # the C's FULL.PRG addresses -> this program's; None for FULL.PRG
SITE_BASE_SYMBOL = "fmp_site_zero"               # sched_target.c's doorbell base in the editor's build: 0, never mapped
EDITOR_SITES_SYMBOL = "fmp_editor_sites"         # ...and its table of the shared routines (editor_sites_source)

CROSS = "m68k-linux-gnu-"
# -Os, not -O2: the C must end below the generators' scratch at 0x50000 when test_splice loads it 0x4000 up (-O2 ran
# past it: 0x25b9a bytes against -Os's 0x1e560 then), and a smaller program leaves an ST more free memory.
# ALIGNMENT_FLAGS: without them GCC 16 joins adjacent byte stores (store merging) and loads (the bswap pass) into word /
# long accesses at odd addresses, an address error on a 68000 (docs/gotchas.md, Alignment; test_build_tools.py checks).
# Not -fno-expensive-optimizations, which also stops the load merging: it miscompiled pack_bytes (a register never loaded)
ALIGNMENT_FLAGS = ["-fno-store-merging", "-fdisable-tree-bswap"]
CFLAGS = ["-mcpu=68000", "-Os", *ALIGNMENT_FLAGS, "-fomit-frame-pointer", "-ffreestanding", "-fno-builtin", "-fno-pic",
          "-fno-delete-null-pointer-checks", "-fno-tree-loop-distribute-patterns", "-Wall", "-Wextra", "-Werror",
          "-std=c99", "-DFMP_PINNED", f"-I{RECREATE / 'include'}", f"-I{KIT_INCLUDE}",
          "-ffunction-sections", "-fdata-sections"]   # a section per function, so --gc-sections drops the unreached ones
CFLAGS += [f"-D{define}" for define in PROFILE.defines]

GHIDRA_TEXT = 0x10000            # names.txt / Ghidra addresses = text offset + this
GLOBALS_END = PROFILE.globals_end   # end of the undeclared globals (module docstring, point 1)
SPLICE_BASE = GLOBALS_END        # where the compiled code starts
ADDRESS_BASE_SYMBOL = "fmp_ghidra_zero"   # FMP_ADDR's symbol at 0 (include/addrs.h)
JMP_ABS_L = 0x4ef9               # jmp (xxx).l
JMP_BYTES = callsites.JMP_BYTES

PRG_HEADER = struct.Struct(prg.PRG_HEADER_FORMAT)
PRG_MAGIC = 0x601a

# ELF (32-bit big-endian m68k): only what reading the linked splice needs
SHT_SYMTAB, SHT_RELA = 2, 4
R_68K_32, R_68K_PC32, R_68K_PC16, R_68K_PC8 = 1, 4, 5, 6


SPLICES = tuple(f for f in catalog.FUNCTIONS if f.splice)
# every row gets a stub, the unspliced ones too: nothing in the program jumps to theirs (their entries keep the original's
# code, which nothing reaches: reach.py), but test_splice.py enters the C through them, so all of the C is verified on
# the 68000 as it is built (STATUS.md, "make test on the target")
STUBBED = tuple(catalog.FUNCTIONS)
# spliced C calls unspliced C too; DATA_SOURCES hold native data and no catalog function (include/world_state.h)
DATA_SOURCES = [RECREATE / "src" / "world_state.c"]
# the editor's C calls the game's library C, in any source: all of them, --gc-sections keeping what it reaches
C_SOURCES = sorted({RECREATE / "src" / f.source for f in catalog.FUNCTIONS} | set(DATA_SOURCES)) if ADDRESS_MAP is None \
    else sorted((RECREATE / "src").glob("*.c"))
ARG_BYTES = catalog.ARG_BYTES
# the target's own C and assembler beside the cores: the runtime helpers, the doorbell, the hardware doors, TOS traps
TARGET_SOURCES = [HERE / "runtime.c", HERE / "sched_target.c", HERE / "hw_target.c", HERE / "tos_trap.S"]
# a GEMDOS header's flags: none (the original's are 0 too: no fast-load, no TT RAM)
PRG_FLAGS = 0


def c_symbol(splice):
    """the C function a row names (catalog `symbol` where the original's name cannot be one: main, _start)"""
    return splice.symbol or splice.name


def stub_symbol(splice):
    return f"fmp_splice_{c_symbol(splice)}"


# GCC may use d1/a0/a1 freely; an original function that never wrote them left them as its caller had
# them, and hand-written callers count on that (build_move_graph keeps a0/a1 across hex_step_on_board).
# The stub keeps them; callsites.py refuses only callers reading one the ORIGINAL wrote (an output).
SAVED_SCRATCH_REGISTERS = ("d1", "a0", "a1")
# THE INHERITED REGISTERS (include/regs.h): a few original functions read a d4-d7 their caller left, and the C reads
# those from fmp_regs. The start stub loads it from the CPU (what TOS left); the stub of every function that can reach
# such a read (atari/splice/inherited.py) loads the caller's d4-d7 for the call and puts the C's shadows back after.
SHADOWS = "fmp_regs"
SHADOW_REGISTERS = "%d4-%d7"
SHADOW_LONGS = 4


# THE ORIGINAL'S SELF-MODIFYING CODE: {address: (bytes, why)}, what the original writes into its own code. Nothing else
# reads it back, and the native C does not run that code, so it no longer writes them (batch 137): test_splice leaves
# these bytes out of the comparison, the standalone program keeps zeros there.
SELF_MODIFIED = PROFILE.self_modified

# THE START-UP: _start's and crt0's entries take one stub that does what C cannot, the original crt0's stack move
# (basepage + text + data + BSS + CRT0_STACK_BYTES, even), a4 set to the small-data base as crt0_set_a4 does (no
# original code should run, but any that did would need it), then the C crt0(basepage): the Mshrink, main and
# Pterm0. Neither returns.
START_STUBS = {"_start", "crt0"}
START_C = "crt0"
BASEPAGE_LENGTHS = (0x0c, 0x14, 0x1c)            # the basepage's text, data and BSS lengths
CRT0_STACK_BYTES = 0x2100
FMP_A4 = PROFILE.c_a4                            # include/addrs.h: FULL.PRG's, as the C spells it (the map moves it)
# AN INTERRUPT HANDLER (catalog irq=True) is entered through an exception frame and must keep every register: its
# stub keeps the ones GCC may change (d0-d1/a0-a1; GCC keeps the rest), calls the C, and ends as the original
# does -- `rte`, or for a handler that chains to the vector it replaced, a jump through that saved vector (whose own
# `rte` ends the interrupt).
IRQ_SAVED = "%d0-%d1/%a0-%a1"
IRQ_CHAINS = {"timer_c_handler": "saved_timer_c_vector"}   # the vector it replaced (src/platform.c)


def _start_stub(splice, release=False):
    lines = [f"\tmovem.l {SHADOW_REGISTERS},{SHADOWS}\t| what TOS left in d4-d7 (include/regs.h)",
             "\tmove.l 4(%sp),%a0\t\t| the basepage TOS hands the program",
             f"\tmove.l {BASEPAGE_LENGTHS[0]:#x}(%a0),%d0"]
    lines += [f"\tadd.l {at:#x}(%a0),%d0" for at in BASEPAGE_LENGTHS[1:]]
    lines += [f"\tadd.l #{CRT0_STACK_BYTES:#x},%d0", "\tmove.l %d0,%d1", "\tadd.l %a0,%d1", "\tand.l #-2,%d1",
              "\tmove.l %d1,%sp\t\t| the stack moved as the original crt0 moves it",
              # a4: the original's small-data base; the release program has no original data (atari/release/)
              "\tsuba.l %a4,%a4" if release else f"\tlea {ADDRESS_BASE_SYMBOL}+{FMP_A4:#x},%a4", "\tmove.l %a0,-(%sp)\t\t| basepage",
              f"\tjsr {START_C}", "\tbra.s .\t\t| crt0 ends in Pterm0"]
    return lines


# THE SAMPLE PLAYER'S TIMER A HANDLERS tick 15,360 times a second under the music, about 520 cycles apart. Their stubs do
# the tick in the original's instructions ($24B02, $24B5A, $24BD6: the next sample byte, the end compared, its three
# YM2149 (register, value) pairs from sample_ym_table by a movep.l and a movep.w to the PSG's ports) and call the C only
# when the sample ran past its end: the handler's *_end (src/sound.c, "THE TICK AND THE END"). The C's tick behind
# _irq_stub took 434 cycles to the original's 302, and the music hissed (STATUS.md "The music's hiss").
SAMPLE_TICK_IRQS = {"sample_irq_once": "sample_once_end", "sample_irq_repeat": "sample_repeat_end",
                    "music_irq": "music_step_end"}
SAMPLE_TICK_SAVED = "%d0-%d1/%a0"                # what the tick uses; the end's C call keeps a1 as well
SAMPLE_YM_SHIFT = 3                              # sample_ym_table: 8 bytes an entry (SAMPLE_YM_ENTRY)
PSG_PORTS = "(-0x7800).w"                        # $FFFF8800, short absolute: the select port, the data port 2 on


def _sample_tick_stub(end):
    return [f"\tmovem.l {SAMPLE_TICK_SAVED},-(%sp)",
            "\tmovea.l sample_read_ptr,%a0", "\tmoveq #0,%d0", "\tmove.b (%a0)+,%d0", "\tmove.l %a0,sample_read_ptr",
            "\tcmpa.l sample_end_ptr,%a0", "\tbgt.s 1f\t\t| past the end (a signed compare, as the original's)",
            "\tlea sample_ym_table,%a0", f"\tlsl.w #{SAMPLE_YM_SHIFT},%d0", "\tadda.w %d0,%a0",
            "\tmove.l (%a0)+,%d1\t\t| pairs 1-2: select, data, select, data", "\tmove.w (%a0),%d0\t\t| pair 3",
            f"\tlea {PSG_PORTS},%a0", "\tmovep.l %d1,0(%a0)", "\tmovep.w %d0,0(%a0)",
            f"\tmovem.l (%sp)+,{SAMPLE_TICK_SAVED}", "\trte",
            "1:\tmove.l %a1,-(%sp)", f"\tjsr {end}", "\tmove.l (%sp)+,%a1",
            f"\tmovem.l (%sp)+,{SAMPLE_TICK_SAVED}", "\trte"]


def _irq_stub(splice):
    if splice.name in SAMPLE_TICK_IRQS:
        return _sample_tick_stub(SAMPLE_TICK_IRQS[splice.name])
    lines = [f"\tmovem.l {IRQ_SAVED},-(%sp)", f"\tjsr {c_symbol(splice)}", f"\tmovem.l (%sp)+,{IRQ_SAVED}"]
    chain = IRQ_CHAINS.get(splice.name)
    if chain:
        return lines + [f"\tmove.l {chain},-(%sp)\t| the vector it replaced, its rte the end",
                        "\trts"]
    return lines + ["\trte"]


def shadowed_entries():
    """the entries whose call can reach a read of an inherited d4-d7"""
    import inherited
    found, _, _, _ = inherited.analyse()
    return {entry for entry, registers in found.items() if set(registers) & {"d4", "d5", "d6", "d7"}}


def stub_source(splices, shadowed=frozenset(), release=False):
    """GNU as source for every stub: on entry the original's arguments sit at 4(%sp), or in the registers the catalog
    row's `regs` names (a None entry is stacked, in order). `release`: for the program without the original's address
    map (atari/release/), whose start stub sets no small-data base, and whose link drops the stubs nothing names: each
    stub then has a section of its own."""
    lines = ["| Generated by atari/splice/splice.py: original calling convention -> GCC's.", "\t.text"]
    for splice in splices:
        if release:
            lines += ["", f'\t.section .text.{stub_symbol(splice)},"ax"']
        lines += ["", f"\t.globl {stub_symbol(splice)}", "\t.even", f"{stub_symbol(splice)}:"]
        if splice.name in START_STUBS:
            lines += _start_stub(splice, release)
            continue
        if splice.irq:
            lines += _irq_stub(splice)
            continue
        lines += _call_stub(splice, splice.entry in shadowed)
    return "\n".join(lines) + "\n"


def _call_stub(splice, shadowed):
    """An ordinary function's stub: the arguments pushed widened to longs, the C called. Words
    are widened in d0, or in d1 when d0 holds an argument (draw_char's character): the stub keeps d1 anyway. A row with
    `outs` gets a buffer reserved first and a pointer to it as the C's last argument; after the call the out registers
    are loaded from it, and the saved scratch is put back but for the ones that are outs (udivmod32's d1)."""
    registers = list(splice.regs) + [None] * (len(splice.args) - len(splice.regs))
    offsets, at = [], 0
    for kind, register in zip(splice.args, registers):
        offsets.append(at if register is None else None)
        if register is None:
            at += ARG_BYTES.get(kind, 0)
    widen = "d1" if "d0" in registers else "d0"
    if widen in registers and any(kind == "w" for kind in splice.args):
        raise SystemExit(f"{splice.name}: arguments in both d0 and d1 and a word to widen: no scratch left")
    saved = [r for r in SAVED_SCRATCH_REGISTERS if r not in splice.outs]
    saved_list = "/".join(f"%{r}" for r in saved)
    lines = [f"\tmovem.l {saved_list},-(%sp)\t| callers may count on these being kept"] if saved else []
    shadows = SHADOW_LONGS if shadowed else 0
    lines += [f"\tmove.l {SHADOWS}+{4 * n},-(%sp)" for n in reversed(range(shadows))]
    lines += [f"\tmovem.l {SHADOW_REGISTERS},{SHADOWS}\t| the caller's d4-d7, for the C that reads one"] if shadows else []
    outs = 4 * len(splice.outs)
    lines += [f"\tlea -{outs}(%sp),%sp\t\t| the out registers' buffer", "\tpea (%sp)\t\t| ...the C's last argument"] \
        if outs else []
    kept = 4 * len(saved) + 4 * shadows + outs
    pushed = kept + (4 if outs else 0)
    for kind, offset, register in reversed(list(zip(splice.args, offsets, registers))):
        if register is not None:               # glue: the argument in its register
            if kind == "l":
                lines += [f"\tmove.l %{register},-(%sp)"]
            else:
                lines += [f"\tmove.w %{register},%{widen}", f"\text.l %{widen}", f"\tmove.l %{widen},-(%sp)"]
            pushed += 4
            continue
        source = 4 + offset + pushed
        if kind in catalog.VARARGS:            # on target both are the real address
            lines += [f"\tlea {source}(%sp),%a0", "\tmove.l %a0,-(%sp)"]
        elif kind == "l":
            lines += [f"\tmove.l {source}(%sp),-(%sp)"]
        else:
            lines += [f"\tmove.w {source}(%sp),%{widen}", f"\text.l %{widen}", f"\tmove.l %{widen},-(%sp)"]
        pushed += 4
    lines += [f"\tjsr {c_symbol(splice)}", f"\tlea {pushed - kept}(%sp),%sp"]   # the arguments and the out pointer
    lines += [f"\tmove.l (%sp)+,%{register}\t\t| out" for register in splice.outs]   # move leaves the rest alone
    lines += [f"\tmove.l (%sp)+,{SHADOWS}+{4 * n}" for n in range(shadows)]   # move leaves d0 alone
    if splice.returns_zero:
        lines += ["\tmoveq #0,%d0"]
    lines += [f"\tmovem.l (%sp)+,{saved_list}"] if saved else []    # movem leaves d0 and the flags alone
    return lines + ["\trts"]


# THE PINNED DEFINITIONS (include/fmp_at.h): the native C's tables and globals, each in a section `.fmp.at.<address>`
# linked AT its original address, where the original's code finds it too. Its bytes are the original's there (checked:
# pinned_problems), so the program file already holds them and nothing is added.
PINNED_PREFIX = ".fmp.at."
# EMB_AT (include/fmp_at.h): the editor's own globals, pinned at their EMBLEMES.TOS address as it is (no map)
EDITOR_PINNED_PREFIX = ".emb.at."


def pinned_sections(objects):
    """{section name: its address in this program, None when it has none} for every pinned definition the objects
    hold (include/fmp_at.h): FMP_AT's FULL.PRG address through the address map (EMBLEMES.TOS: the global of the same
    name), EMB_AT's as it is"""
    found = {}
    for obj in objects:
        for name, _ in elf_sections(obj)[1]:
            prefix = next((p for p in (PINNED_PREFIX, EDITOR_PINNED_PREFIX) if name.startswith(p)), None)
            if prefix is None:
                continue
            spelled = name[len(prefix):]
            if spelled != spelled.lower() or not spelled.startswith("0x"):
                raise SystemExit(f"{obj.name}: {prefix}{spelled}: write the address as names.txt does, 0x and "
                                 f"lower-case hex (include/fmp_at.h)")
            address = int(spelled, 16)
            if prefix == EDITOR_PINNED_PREFIX and ADDRESS_MAP is None:
                raise SystemExit(f"{obj.name}: EMB_AT({spelled}) in {PROFILE.program_name}'s splice: the editor's alone")
            found[name] = address if ADDRESS_MAP is None or prefix == EDITOR_PINNED_PREFIX else ADDRESS_MAP.placed(address)
    return found


def pinned_script(pinned):
    """the linker script's lines placing each pinned section at its address. FULL.PRG's: KEEP, every definition is
    checked against the original, used or not. The editor's: only what its C reaches stays (the game's C holds
    definitions EMBLEMES.TOS has no counterpart for); one with no address there is discarded, and the link refuses
    the C that reaches it"""
    keep = ADDRESS_MAP is None
    placed = sorted(((name, address) for name, address in pinned.items() if address is not None), key=lambda p: p[1])
    lines = "".join(f"  {name} {address:#x} : {{ {'KEEP(' if keep else ''}*({name}){')' if keep else ''} }}\n"
                    for name, address in placed)
    unplaced = [name for name, address in pinned.items() if address is None]
    return lines + (f"  /DISCARD/ : {{ {' '.join(f'*({name})' for name in sorted(unplaced))} }}\n" if unplaced else "")


def linker_script(base, pinned=None):
    return f"""/* Generated by atari/splice/splice.py. One output section at the splice base; -q keeps its
   relocations so every absolute longword can become a GEMDOS fixup. The stubs are the only roots: --gc-sections
   drops whatever they do not reach -- the host-only (splice=False) functions a source file also holds. The pinned
   definitions (include/fmp_at.h) each at its original address. */
fmp_ghidra_zero = 0;
{SITE_BASE_SYMBOL} = 0;
SECTIONS
{{
{pinned_script(pinned or {})}  . = {base:#x};
  .splice : {{ KEEP(*stubs.o(.text)) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) }}
  /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) *(.debug*) }}
}}
"""


def run(command):
    result = subprocess.run([str(part) for part in command], capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(f"{' '.join(map(str, command))}\n{result.stdout}{result.stderr}")
    return result.stdout


def editor_sites_source():
    """GNU as source for the editor's build: the shared routines' (FULL.PRG entry, end, the editor's entry), count
    first, as plain longs (Ghidra addresses: sched_target.c's editor_site moves a FULL.PRG wait site with them). None
    for FULL.PRG's build"""
    if ADDRESS_MAP is None:
        return ""
    rows = ADDRESS_MAP.shared_routines()
    lines = ["", "\t.section .rodata.fmp_editor_sites", "\t.even", f"\t.globl {EDITOR_SITES_SYMBOL}",
             f"{EDITOR_SITES_SYMBOL}:", f"\t.long {len(rows)}"]
    lines += [f"\t.long {entry:#x}, {end:#x}, {ours:#x}" for entry, end, ours in rows]
    return "\n".join(lines) + "\n"


def compile_and_link(build, replaced=None):
    """the splice's ELF, built in `build`; `replaced` maps a source to the file compiled in its place (a mutant)"""
    replaced = replaced or {}
    build.mkdir(parents=True, exist_ok=True)
    (build / "stubs.S").write_text(stub_source(STUBBED, shadowed_entries()) + editor_sites_source())
    objects = []
    for source in [replaced.get(path, path) for path in [*C_SOURCES, *TARGET_SOURCES]] + [build / "stubs.S"]:
        obj = build / (source.stem + ".o")
        run([CROSS + "gcc", *CFLAGS, "-c", source, "-o", obj])
        objects.append(obj)
    (build / "splice.ld").write_text(linker_script(SPLICE_BASE, pinned_sections(objects)))
    elf = build / "splice.elf"
    run([CROSS + "ld", "-q", "-nostdlib", "--gc-sections", "-T", build / "splice.ld", "-Map", build / "splice.map", "-o", elf,
         *objects])
    return elf


# ---- ELF -----------------------------------------------------------------------------------------

def elf_sections(path):
    """(the file's bytes, [(name, section header fields)]) of a 32-bit big-endian ELF, linked or relocatable"""
    data = path.read_bytes()
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 2:
        raise SystemExit(f"{path}: not a 32-bit big-endian ELF")
    shoff, = struct.unpack_from(">I", data, 32)
    shentsize, shnum, shstrndx = struct.unpack_from(">HHH", data, 46)
    sections = [struct.unpack_from(">IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
    names_at = sections[shstrndx][4]
    return data, [(data[names_at + s[0]:data.index(b"\0", names_at + s[0])].decode(), s) for s in sections]


def _symbols(data, sections):
    """([each symbol's name, by index], {name: value}) of an ELF's symbol table"""
    symtab = next(s for s in sections if s[1] == SHT_SYMTAB)
    strtab = sections[symtab[6]]
    symbols, names = {}, []
    for i in range(symtab[5] // 16):
        st_name, value, _, _, _, _ = struct.unpack_from(">IIIBBH", data, symtab[4] + i * 16)
        end = data.index(b"\0", strtab[4] + st_name)
        names.append(data[strtab[4] + st_name:end].decode())
        symbols[names[-1]] = value
    return names, symbols


def _relocations(data, sections, names, index):
    """[(address, R_68K type, symbol)] of the section at `index` (a linked -q ELF's addresses are absolute)"""
    found = []
    for s in sections:
        if s[1] == SHT_RELA and s[7] == index:
            for i in range(s[5] // 12):
                offset, info, _ = struct.unpack_from(">IIi", data, s[4] + i * 12)
                found.append((offset, info & 0xff, names[info >> 8]))
    return found


def read_elf(path, section=".splice"):
    """The section's address and bytes (the splice's one output section), its R_68K relocations, the symbol table."""
    data, named = elf_sections(path)
    sections = [s for _, s in named]
    text = dict(named)[section]
    names, symbols = _symbols(data, sections)
    return text[3], data[text[4]:text[4] + text[5]], _relocations(data, sections, names, sections.index(text)), symbols


SHT_NOBITS = 8


def read_pinned(path):
    """[(section name, address, bytes, {relocated longword's address: its symbol})] of a linked ELF's pinned sections,
    FMP_AT's and EMB_AT's"""
    data, named = elf_sections(path)
    sections = [s for _, s in named]
    names, _ = _symbols(data, sections)
    pinned = []
    for index, (name, s) in enumerate(named):
        if name.startswith((PINNED_PREFIX, EDITOR_PINNED_PREFIX)):
            blob = bytes(s[5]) if s[1] == SHT_NOBITS else data[s[4]:s[4] + s[5]]
            relocations = _relocations(data, sections, names, index)
            if any(kind != R_68K_32 for _, kind, _ in relocations):
                raise SystemExit(f"{name}: a relocation other than an absolute longword in pinned data")
            pinned.append((name, s[3], blob, {address: symbol for address, _, symbol in relocations}))
    return pinned


def pinned_problems(body, fixups, pinned, end):
    """Each pinned definition against the original at its address: [problems]. `body` is the program from GHIDRA_TEXT
    (the undeclared globals' zeros included, to `end`); `fixups` the original's. A byte the C does not relocate must be
    the original's, and no original fixup may fall on it; a longword the C relocates must be one the original relocates
    too, to the same address (in the file: the address less GHIDRA_TEXT)."""
    problems = []
    for name, address, blob, relocated in pinned:
        at = address - GHIDRA_TEXT
        if address < GHIDRA_TEXT or address + len(blob) > end:
            problems.append(f"{name}: {len(blob)} B at ${address:X} is outside the program (${GHIDRA_TEXT:X}..${end:X})")
            continue
        relocated = relocated if isinstance(relocated, dict) else dict.fromkeys(relocated)   # {address: symbol}, or a set
        pointers = {a - address: symbol for a, symbol in relocated.items()}
        for offset in sorted(pointers):
            linked, = struct.unpack_from(">I", blob, offset)
            if pointers[offset] == ADDRESS_BASE_SYMBOL and ADDRESS_MAP is not None:
                linked = ADDRESS_MAP.named(linked)    # a FULL.PRG address the table names (FMP_DATA): the editor's
                if linked is None:
                    problems.append(f"{name}+{offset:#x}: a FULL.PRG address {PROFILE.names} has no name for")
                    continue
            filed, = struct.unpack_from(">I", body, at + offset)
            if at + offset not in fixups or (linked - GHIDRA_TEXT) & 0xffffffff != filed:
                problems.append(f"{name}+{offset:#x}: the C's pointer to ${linked:X} is not the original's "
                                f"{'pointer to $%X' % (filed + GHIDRA_TEXT) if at + offset in fixups else 'plain longword'}")
        covered = {offset + k for offset in pointers for k in range(4)}
        for offset, byte in enumerate(blob):
            if offset in covered:
                continue
            if body[at + offset] != byte:
                problems.append(f"{name}+{offset:#x}: the C's byte {byte:#04x} is not the original's "
                                f"{body[at + offset]:#04x} at ${address + offset:X}")
                break
        stray = [f for f in fixups if at - 4 < f < at + len(blob) and f - at not in pointers]   # ends in it, too
        if stray:
            problems.append(f"{name}: the original relocates the longword at ${stray[0] + GHIDRA_TEXT:X}, the C does not")
    return problems


# ---- PRG -----------------------------------------------------------------------------------------

def load_prg(path):
    """Header fields, TEXT+DATA and the sorted fixup offsets, through tools/prg.py."""
    data = path.read_bytes()
    head = prg.parse_header(data)
    if head["magic"] != PRG_MAGIC or head["absf"]:
        raise SystemExit(f"{path}: not a relocatable GEMDOS program")
    body = data[prg.HEADER_LEN:prg.HEADER_LEN + head["tlen"] + head["dlen"]]
    return {"tlen": head["tlen"], "dlen": head["dlen"], "blen": head["blen"], "flags": head["flags"], "body": body,
            "fixups": sorted(prg.parse_reloc(data, head))}


def make_fixups(body, relocations, program_end):
    """Each absolute longword in `body` (the program's bytes from GHIDRA_TEXT, linked there) made text-relative, as a
    GEMDOS fixup holds it: [the fixups' offsets]. PC-relative relocations need nothing."""
    fixups = []
    for address, kind, symbol in relocations:
        if kind in (R_68K_PC32, R_68K_PC16, R_68K_PC8):
            continue
        if kind != R_68K_32:
            raise SystemExit(f"relocation type {kind} at {address:#x}: only R_68K_32 can become a GEMDOS fixup")
        at = address - GHIDRA_TEXT
        value, = struct.unpack_from(">I", body, at)
        # Against the address-space base, GCC may split `base + offset` into a relocated base and a plain
        # offset (lea fmp_ghidra_zero,a4 ... then the offset added elsewhere): the value can be anything,
        # and relocating it by the load shift is still right, because the code stays linear in the base.
        if symbol not in (ADDRESS_BASE_SYMBOL, SITE_BASE_SYMBOL) and not GHIDRA_TEXT <= value < program_end:
            raise SystemExit(f"absolute longword {value:#x} at {address:#x} ({symbol}) points outside the program")
        if symbol == ADDRESS_BASE_SYMBOL and ADDRESS_MAP is not None:
            # a FULL.PRG address the C names (FMP_ADDR, FMP_ENTRY): this program's of the same name, or refused. By
            # name alone: nothing checks the bytes at an address the code holds (target.py), and a split
            # `base + offset` has no name to go by
            mapped = ADDRESS_MAP.named(value)
            if mapped is None:
                raise SystemExit(f"the C names FULL.PRG's {value:#x} at {address:#x}: {PROFILE.names} has no "
                                 f"routine or global of that name")
            value = mapped
        struct.pack_into(">I", body, at, (value - GHIDRA_TEXT) & 0xffffffff)   # text-relative, wrapping
        fixups.append(at)
    return fixups


def build_prg(original, elf):
    base, blob, relocations, symbols = read_elf(elf)
    if base != SPLICE_BASE:
        raise SystemExit(f"the link put .splice at {base:#x}, not {SPLICE_BASE:#x}")
    program_end = GHIDRA_TEXT + original["tlen"] + original["dlen"] + original["blen"]
    if SPLICE_BASE < program_end:
        raise SystemExit(f"splice base {SPLICE_BASE:#x} is inside the program (ends {program_end:#x})")
    body = bytearray(original["body"])
    body += bytes(SPLICE_BASE - GHIDRA_TEXT - len(body))       # the undeclared globals, now zeros
    fixups = set(original["fixups"])
    problems = pinned_problems(body, fixups, read_pinned(elf), SPLICE_BASE)
    if problems:
        raise SystemExit("pinned definitions that are not the original's data (include/fmp_at.h):\n  "
                         + "\n  ".join(problems))
    body += blob

    blob_fixups = make_fixups(body, relocations, SPLICE_BASE + len(blob))

    patched = []
    for splice in SPLICES:
        at = splice.entry - GHIDRA_TEXT
        # an original fixup under the jmp relocated bytes that are dead once the entry jumps away (an opening
        # `move.w $abs.l,d0`); it would corrupt the jmp's operand, so it goes, and the jmp's own takes its place
        if any(at - 4 < f < at for f in fixups):
            raise SystemExit(f"{splice.name}: a fixup before the entry reaches into the six bytes the jmp overwrites")
        fixups -= {f for f in fixups if at <= f < at + JMP_BYTES}
        stub = symbols[stub_symbol(splice)]
        struct.pack_into(">HI", body, at, JMP_ABS_L, stub - GHIDRA_TEXT)
        fixups.add(at + 2)
        patched.append((splice, stub))

    fixups.update(blob_fixups)
    header = PRG_HEADER.pack(PRG_MAGIC, original["tlen"], len(body) - original["tlen"], 0, 0, 0, original["flags"], 0)
    assert original["flags"] == PRG_FLAGS        # the standalone build writes PRG_FLAGS without the original
    return header + bytes(body) + encode_reloc_table(sorted(fixups)), patched, blob_fixups, len(blob)


def verify(original, new_path, patched, blob_fixups):
    """The new file against the original: every byte and every fixup the splice did not mean to change."""
    new = load_prg(new_path)
    body, old_body = new["body"], original["body"]
    if new["tlen"] != original["tlen"]:
        raise SystemExit("TEXT length changed")
    changed = {a for splice, _ in patched for a in range(splice.entry - GHIDRA_TEXT,
                                                         splice.entry - GHIDRA_TEXT + JMP_BYTES)}
    stray = [a for a in range(len(old_body)) if a not in changed and body[a] != old_body[a]]
    if stray:
        raise SystemExit(f"{len(stray)} original byte(s) changed outside the patched entries, first at "
                         f"{stray[0] + GHIDRA_TEXT:#x}")
    if any(body[len(old_body):SPLICE_BASE - GHIDRA_TEXT]):
        raise SystemExit("the globals' band is not all zeros")
    kept = {f for f in original["fixups"] if f not in changed}         # the ones under a jmp went (build_prg)
    missing = kept - set(new["fixups"])
    if missing:
        raise SystemExit(f"{len(missing)} original fixup(s) lost, first at {min(missing) + GHIDRA_TEXT:#x}")
    expected = kept | {splice.entry - GHIDRA_TEXT + 2 for splice, _ in patched} | set(blob_fixups)
    if set(new["fixups"]) != expected:
        raise SystemExit("the fixup table holds entries the splice did not make")
    return new


def text_end():
    """The Ghidra address just past the original's TEXT: where the last names.txt function ends."""
    return GHIDRA_TEXT + prg.parse_header(ORIGINAL_PRG.read_bytes())["tlen"]


def main():
    PROFILE.original_bytes()                     # the original in bin/, or a one-line refusal (make test starts here)
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out", type=Path, help="the program (default: FULL.PRG in --build)")
    parser.add_argument("--define", action="append", default=[], metavar="NAME=VALUE",
                        help="a build-time switch for the C (-D NAME=VALUE)")
    parser.add_argument("--build", type=Path, default=BUILD, help="where the objects, the ELF and (without --out) "
                        "FULL.PRG go")
    parser.add_argument("--source", action="append", default=[], metavar="SOURCE=FILE",
                        help="compile FILE in place of SOURCE (relative to recreate/, e.g. src/hex.c)")
    parser.add_argument("--include", type=Path, action="append", default=[], metavar="DIR",
                        help="a header folder searched before include/ (a header mutant's copy of it)")
    options = parser.parse_args()
    if options.out is None:
        options.out = options.build / PROFILE.program_name
    CFLAGS.extend(f"-D{define}" for define in options.define)
    CFLAGS[:0] = [f"-I{folder.resolve()}" for folder in options.include]
    replaced = {}
    for pair in options.source:
        source, _, file = pair.partition("=")
        if (RECREATE / source).resolve() not in [*C_SOURCES, *TARGET_SOURCES] or not file:
            parser.error(f"--source {pair}: SOURCE=FILE, SOURCE one of the build's sources")
        replaced[(RECREATE / source).resolve()] = Path(file).resolve()
    ends = callsites.function_ends(NAMES, text_end())
    refused = {name: found for name, found in callsites.check_all(ORIGINAL_PRG.read_bytes(), SPLICES, GHIDRA_TEXT,
                                                                  ends).items() if found}
    targets = callsites.branch_targets(ORIGINAL_PRG.read_bytes(), ends, GHIDRA_TEXT)
    spliced = {f.entry for f in SPLICES}
    original_bytes = ORIGINAL_PRG.read_bytes()
    bad_entries = {f.name: found for f in SPLICES
                   if (found := callsites.entry_problems(f, ends, targets, spliced, original_bytes, GHIDRA_TEXT))}
    if bad_entries:
        raise SystemExit("entries that cannot take the jmp:\n"
                         + "\n".join(f"  {name}: {'; '.join(found)}" for name, found in bad_entries.items()))
    if refused:
        raise SystemExit("callers that would break with GCC code in place (mark them splice=False in catalog.py):\n"
                         + "\n".join(f"  {name}: {'; '.join(found)}" for name, found in refused.items()))
    original = load_prg(ORIGINAL_PRG)
    elf = compile_and_link(options.build, replaced)
    image, patched, blob_fixups, blob_bytes = build_prg(original, elf)
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_bytes(image)
    new = verify(original, options.out, patched, blob_fixups)
    if PROFILE.whole_program:                    # no original function left to run (reach.py)
        import reach
        unreached = reach.check(elf)
        if unreached:
            raise SystemExit("original code still reachable in the spliced program:\n" + "\n".join(unreached))
    print(f"{options.out}: {len(image)} B (original {ORIGINAL_PRG.stat().st_size} B)")
    print(f"  TEXT {new['tlen']:#x} unchanged; DATA {original['dlen']:#x} -> {new['dlen']:#x} "
          f"(globals {GLOBALS_END - GHIDRA_TEXT - original['tlen'] - original['dlen']:#x} B + splice "
          f"{blob_bytes:#x} B at ${SPLICE_BASE:X}); BSS {original['blen']} -> {new['blen']}")
    print(f"  fixups {len(original['fixups'])} -> {len(new['fixups'])} "
          f"({len(patched)} jumps + {len(blob_fixups)} in the C)")
    for splice, stub in patched:
        print(f"  ${splice.entry:X} {splice.name:28} -> stub ${stub:X}")


if __name__ == "__main__":
    main()
