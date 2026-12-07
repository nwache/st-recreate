"""The spliced FULL.PRG against the original, both RUN on the Musashi 68000 core.

    make splice        # builds build/splice/FULL.PRG, then runs this file

`make test` compares the C on the host with the original's instructions. This compares the two
PROGRAMS: each is loaded and relocated by the kit's loader, and each case enters the spliced one at the
ORIGINAL address, so what runs is the patched `jmp`, the generated stub and GCC's 68000 code, fixups
and all. The original runs the original function on the same inputs. Every byte outside the stack band,
the D0 the function returns and every register its callers keep (d3-d7, a2-a6) must agree.

The cases are the catalog's own generators (test/cases.py), the same ones test_catalog.py runs.

FMP_SPLICE_PROGRAM=standalone runs the standalone FULL.PRG (atari/standalone/) in the spliced one's place, through the
same entries: there every byte of the original's code is ILLEGAL, so a C that read one, wrote one or jumped into one
differs or traps. Its sinks (the bytes the C writes into what was self-modifying code) are left out of the comparison.

Both programs are loaded at LOAD_BASE, NOT at the Ghidra base 0x10000: at 0x10000 an absolute address
that never got its fixup (a constant used without FMP_ADDR, a dropped relocation) would hold the right
value by coincidence. Here it points 0x4000 off and the case fails. The generators move every address
inside the program by SHIFT; scratch inputs stay put.
"""
import os
import re
import sys
import zlib
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parents[1]
sys.path.insert(0, str(RECREATE / "test"))
sys.path.insert(0, str(RECREATE))
sys.path.insert(0, str(HERE))

import harness                       # noqa: E402  (binds the kit to this project)
from recreate_kit import project     # noqa: E402
import emu                           # noqa: E402
import loader                        # noqa: E402
import catalog                       # noqa: E402
import oracle_patches                # noqa: E402
from recreate_kit.batch import cases  # noqa: E402
import splice                        # noqa: E402
import callsites                     # noqa: E402

ENDS = callsites.function_ends(splice.PROJECT / "names.txt", splice.text_end())
ORIGINAL_BYTES = splice.ORIGINAL_PRG.read_bytes()

PROGRAM = os.environ.get("FMP_SPLICE_PROGRAM", "splice")
if PROGRAM == "standalone":
    sys.path.insert(0, str(HERE.parent / "standalone"))
    import standalone                # noqa: E402
    SPLICED_PRG, SPLICED_ELF, ELF_SECTION = standalone.BUILD / "FULL.PRG", standalone.BUILD / "standalone.elf", standalone.SECTION
    SINKS = [(at, at + n) for at, (n, _) in standalone.SINKS.items()]
elif PROGRAM == "splice":
    SPLICED_PRG = RECREATE / "build" / "splice" / "FULL.PRG"
    SPLICED_ELF, ELF_SECTION, SINKS = SPLICED_PRG.with_name("splice.elf"), ".splice", []
else:
    raise SystemExit(f"FMP_SPLICE_PROGRAM={PROGRAM}: splice or standalone")
LOAD_BASE = 0x14000                  # not the Ghidra base: see the module docstring
SHIFT = LOAD_BASE - splice.GHIDRA_TEXT
SCRATCH_FLOOR = 0x50000               # the lowest scratch buffer the generators place (project.toml's heap_base note)
A4 = splice.FMP_A4                   # the small-data base at the Ghidra load, moved by the case's shift
# the registers the original's callers keep across a call, seeded so a clobber shows. Not d2: the
# original compiler treats it as scratch (init_player_bits and init_alliances use it without saving it).
KEPT = ("d3", "d4", "d5", "d6", "d7", "a2", "a3", "a5", "a6")
SCRATCH = ("d1", "a0", "a1")         # kept by the stub; compared where the ORIGINAL leaves them alone too
SEEDS = {name: 0x5a5a0000 + 0x1111 * i for i, name in enumerate(KEPT + SCRATCH)}
# ...except a register the function reads as its caller left it (atari/splice/inherited.py): a case is built for the
# harness's 0 there (the overview's first redraw flag, the take-off marker: words), so both programs get a low word
# of 0 -- and a high word that is not, so a stub that failed to load the shadows (include/regs.h) from the registers,
# or to put the C's back, still shows in the C's result or in the caller's kept register
INHERITED_SEED = 0x5a5a0000
import inherited                     # noqa: E402
INHERITED = {entry: {r for r in registers if r in KEPT} for entry, registers in inherited.analyse()[0].items()}
# the spliced side's instruction cap, over the generator's: GCC's -Os code takes more instructions than the original's
# (computer_turn's heaviest case: 1.48 times, 1.63 times the cycles), and a cap is no part of the comparison
SPLICED_INSNS_FACTOR = 2
SPLICE_CASES = 40                    # per function: each case is two whole-image runs
GENERATORS = cases.load_all()
DOORBELL_SYMBOL = "fmp_sched_doorbell"   # sched_target.c: the spliced C's wait sites and stops, rung for the oracle
SPLICED = [f for f in splice.SPLICES if f.name in GENERATORS]
# a slow function's cases split over pytest items as the catalog suite splits them (cases.shard_plan: item k runs cases
# k, k + shards, ...; RECREATE_CASE_SHARDS overrides), the most sharded first so xdist starts them early. With the case
# cache every item reads the same drawn stream, so splitting costs no second draw
SPLICE_PARAMS = sorted((pytest.param(function, shard, shards, id=test_id) for function in SPLICED
                        for shard, shards, test_id in cases.shard_plan(function.name, GENERATORS[function.name],
                                                                       int(os.environ.get(cases.SHARDS_VARIABLE, "0")))),
                       key=lambda param: -param.values[2])


def _load(prg, base):
    saved = loader.LOAD_BASE, loader.PROGRAM_END
    loader.LOAD_BASE = base
    try:
        return bytes(loader.load_image(prg))
    finally:
        loader.LOAD_BASE, loader.PROGRAM_END = saved    # the harness vets its fixed regions against these


@pytest.fixture(scope="module")
def images():
    if not SPLICED_PRG.is_file():
        if PROGRAM == "standalone":               # asked for by name: a skip would read as a green run
            pytest.fail(f"{SPLICED_PRG} is missing: run `make standalone`")
        pytest.skip(f"{SPLICED_PRG} is missing: run `make splice`")
    spliced_bytes = SPLICED_PRG.read_bytes()
    text, data = int.from_bytes(spliced_bytes[2:6], "big"), int.from_bytes(spliced_bytes[6:10], "big")
    end = splice.GHIDRA_TEXT + text + data + SHIFT
    assert end <= SCRATCH_FLOOR, (f"the spliced program ends at {end:#x} at the test's load, past the generators' "
                                  f"scratch from {SCRATCH_FLOOR:#x}: every case writing a buffer there would overwrite its code")
    doorbell = splice.read_elf(SPLICED_ELF, ELF_SECTION)[3][DOORBELL_SYMBOL]
    loads = {}
    for shift in (SHIFT, 0):             # 0: for the generators that cannot move their cases (test_spliced_function)
        original = bytes(oracle_patches.apply(bytearray(_load(splice.ORIGINAL_PRG, splice.GHIDRA_TEXT + shift)),
                                              splice.GHIDRA_TEXT + shift))   # no copy protection, as the C
        spliced = _load(SPLICED_PRG, splice.GHIDRA_TEXT + shift)
        # the jmps (and in the standalone program, the code taken out): no run may write them. The sinks: both runs
        # write them, the original into its own code. From $2BB50 on, the spliced program's memory is its C's own (its
        # code, its globals: the shadows, the doorbell), which the original never uses: all left out of the comparison
        own = range(splice.SPLICE_BASE + shift, end - SHIFT + shift)
        sinks = [range(lo + shift, hi + shift) for lo, hi in SINKS]
        jumps = _runs([a for a in range(own.start) if original[a] != spliced[a] and not any(a in r for r in sinks)])
        loads[shift] = original, spliced, (jumps, sinks, own), doorbell + shift
    return loads


def _runs(addresses):
    """[range] of the sorted addresses' consecutive runs"""
    runs = []
    for address in addresses:
        if runs and runs[-1].stop == address:
            runs[-1] = range(runs[-1].start, address + 1)
        else:
            runs.append(range(address, address + 1))
    return runs


def _run_both(images, shift, function, args, pokes, label):
    original_base, spliced_base, (jumps, sinks, own), doorbell = images[shift]
    seeds = {**SEEDS, **{register: INHERITED_SEED for register in INHERITED.get(function.entry, ())}}
    assert not any(own.start <= a < own.stop for a in pokes if isinstance(a, int)), \
        f"{label}: a case input inside the spliced program's own memory, which the comparison leaves out"
    pokes, schedule = cases.split_schedule(pokes)       # a case's scheduled writes: the same on both programs
    stop = schedule.pop("case_stop", 0)                 # a case's own stop: the original's run ends at the entry, the
    pokes = {**pokes, emu.STACK_TOP + 4: cases.stack_bytes(function, args)}   # spliced C's at its ring of it
    run_stop = stop or (function.stop + shift if function.stop else 0)   # a case's stop is shifted by its generator
    finals, regs_out = [], []
    for base, bell in ((original_base, 0), (spliced_base, doorbell)):
        image = bytearray(base)
        for address, data in pokes.items():
            image[address:address + len(data)] = data
        final, _, regs = emu.run(bytes(image), function.entry + shift, {"a4": A4 + shift, **seeds},
                                 max_insns=GENERATORS[function.name].max_insns * (SPLICED_INSNS_FACTOR if bell else 1),
                                 stop_pc=run_stop, doorbell=bell,
                                 irq_sr=project.current().batch.irq_entry_sr if function.irq else None, **schedule)
        if stop:
            assert emu._LIB.osh_final_pc() == stop, f"{label}: a run did not reach the case's stop {stop:#x}"
        for run in jumps:
            if final[run.start:run.stop] != image[run.start:run.stop]:
                first = next(a for a in run if final[a] != image[a])
                pytest.fail(f"{label}: a run wrote into a patched entry or the code taken out, at {first:#x}")
        finals.append(bytearray(final))
        regs_out.append(regs)
    o_final, s_final = finals
    # project.toml's trap_save_bands: the original's TOS stubs park a1, a2 and their return address there;
    # the spliced C traps through tos_trap.S instead and never writes them
    trap_saves = [a + shift for lo, hi in project.current().trap_save_bands for a in range(lo, hi)]
    for run in [*jumps, *sinks]:
        s_final[run.start:run.stop] = o_final[run.start:run.stop]
    for address in trap_saves:
        s_final[address] = o_final[address]
    s_final[own.start:own.stop] = o_final[own.start:own.stop]
    guard = emu.STACK_GUARD_LO
    if o_final[:guard] != s_final[:guard]:
        first = next(a for a in range(guard) if o_final[a] != s_final[a])
        pytest.fail(f"{label}: memory differs, first at {first:#x}: original {o_final[first]:#x}, splice {s_final[first]:#x}")
    o_regs, s_regs = regs_out
    for ledger in ("events", "dosound", "heap", "malloc_calls"):     # what a TOS call leaves off the image
        assert o_regs[ledger] == s_regs[ledger], f"{label}: {ledger} differ: original {o_regs[ledger]}, splice {s_regs[ledger]}"
    if stop or function.stop:                         # ended mid-run (a case's stop, the halt): no registers, no result
        return
    end = ENDS.get(function.entry)                    # without one (last fn in names.txt), assume all are written
    written = callsites.written_by(ORIGINAL_BYTES, function.entry, end, splice.GHIDRA_TEXT) if end else set(SCRATCH)
    untouched = [r for r in SCRATCH if r not in written]
    # a kept register the ORIGINAL leaves changed on this case (hex_step's a6) is no contract its callers rely
    # on, so it is not held against the splice; every one the original keeps must be kept
    kept = [r for r in KEPT if o_regs[r] == seeds[r]]
    clobbered = [r for r in (*kept, "a4", *untouched) if o_regs[r] != s_regs[r]]
    assert not clobbered, f"{label}: registers differ after the call: " + \
        ", ".join(f"{r} {o_regs[r]:#x} / {s_regs[r]:#x}" for r in clobbered)
    mask = 0xffffffff if function.returns_zero else catalog.RESULT_MASK[function.result]
    assert o_regs["d0"] & mask == s_regs["d0"] & mask, f"{label}: D0 original {o_regs['d0']:#x}, splice {s_regs['d0']:#x}"


@pytest.mark.parametrize("function, shard, shards", SPLICE_PARAMS)
def test_spliced_function(images, function, shard, shards):
    """the cases drawn at SHIFT; a generator that yields none there (it settles its scripts with the host C, whose
    addresses are the Ghidra ones) is drawn and run at shift 0 instead. The stubs, the GCC code and the doorbell are
    verified the same; a program address the C spells without FMP_ADDR is not (it holds the right value at 0)"""
    generator = GENERATORS[function.name]
    host_seed = zlib.crc32(function.name.encode())                # the host differential's (the kit's batch/suite.py)
    seed = host_seed ^ 0x5911                                     # fresh cases, beyond the ones `make test` ran...
    shift = SHIFT if cases.drawn(function.name, generator, seed, SHIFT, 1) else 0
    if not shift:
        # ...but a generator settling its cases at the Ghidra addresses draws `make test`'s own: a fresh draw can make a
        # scene the original survives and the host C does not (computer_turn's: a move onto a hex not adjacent turns the
        # unit to a facing past the turn table, and its sprite index points far past the image)
        seed = host_seed
    for number, (args, pokes) in enumerate(cases.drawn(function.name, generator, seed, shift,
                                                       min(SPLICE_CASES, generator.count))):   # drawn once (cache)
        if not cases.in_shard(number, shard, shards):
            continue
        _run_both(images, shift, function, args, pokes, f"{function.name} case {number}: args {args}")


def test_every_spliced_function_has_cases():
    missing = [f.name for f in splice.SPLICES if f.name not in GENERATORS]
    assert not missing, f"spliced without a generator: {missing}"


# THE BARE-ADDRESS LINT. Loading at $14000 catches a program address the C spells without FMP_ADDR -- but not in the
# cases that run at shift 0 (above), which cover most of the top of the call tree. This reads the source instead: a
# hex literal in the program's range must be inside FMP_ADDR or FMP_AT (include/fmp_at.h), or name a wait / stop PC (*_PC: the sched calls apply
# FMP_ADDR themselves, atari/splice/sched_target.c), or be one of these, each a number rather than an address.
NOT_ADDRESSES = {("src/gfx.c", "0x10000u")}   # copy_160_byte_blocks: dbf's 65536 blocks for a count of 0
PROGRAM_LITERAL = re.compile(r"0x[12][0-9a-fA-F]{4}u?\b")


def test_no_bare_program_addresses():
    bare = []
    for path in sorted([*(RECREATE / "src").glob("*.c"), *(RECREATE / "include").glob("*.h")]):
        for number, line in enumerate(path.read_text().splitlines(), 1):
            code = line.split("/*")[0].split("//")[0]
            for match in PROGRAM_LITERAL.finditer(code):
                before = code[:match.start()]
                named_pc = re.match(r"\s*#define\s+\w+_PC\s", code)
                if before.rstrip().endswith(("FMP_ADDR(", "FMP_AT(")) or named_pc:   # FMP_AT: where a definition is pinned
                    continue
                if (f"src/{path.name}" if path.parent.name == "src" else f"include/{path.name}", match.group()) in NOT_ADDRESSES:
                    continue
                bare.append(f"{path.name}:{number}: {match.group()}")
    assert not bare, "program addresses without FMP_ADDR (a missed relocation on the ST): " + ", ".join(bare)


def test_reach_reports_an_unspliced_function():
    """reach.py's proof, checked on itself: with one reached function's entry taken out of the spliced set, the walk
    must report it (a walk that reported nothing would pass every build)"""
    if PROGRAM != "splice":
        pytest.skip("reach.py is the splice's proof; the standalone program's is its fill (test_standalone.py)")
    if not SPLICED_PRG.is_file():
        pytest.skip(f"{SPLICED_PRG} is missing: run `make splice`")
    import reach
    base, blob, relocations, _ = splice.read_elf(SPLICED_ELF, ELF_SECTION)
    roots = {splice.GHIDRA_TEXT} | reach.roots_in_code(relocations, blob, base, set(ENDS))
    spliced = {f.entry for f in splice.SPLICES}
    assert reach.reached(roots, spliced)[0] == {}, "the build's own proof: nothing reached"
    victim = catalog.BY_NAME["main_menu"].entry          # reached from main, from the program's entry
    seen, _ = reach.reached(roots, spliced - {victim})
    assert victim in seen, "reach.py did not report main_menu once its entry was no longer patched"
