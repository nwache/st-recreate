"""The spliced FULL.PRG against the original, both RUN on the Musashi 68000 core -- or, with FMP_SPLICE_TARGET=emblemes
(make splice-emblemes), the spliced EMBLEMES.TOS against the editor's original, the same way (atari/splice/target.py).

    make test          # = make splice: builds build/splice/FULL.PRG, then runs this file (and its neighbours)

This is FMP's verification (the host differential, which compared the C as a host library, retired at batch 128). It
compares the two PROGRAMS: each is loaded and relocated by the kit's loader, and each case enters the spliced one at
the ORIGINAL address, so what runs is the patched `jmp`, the generated stub and GCC's 68000 code, fixups and all -- or,
for a row that is not spliced, at its stub, which nothing in the program jumps to. The original runs the original
function on the same inputs. Every byte outside the stack band, the D0 the function returns, its `outs` and every
register its callers keep (d3-d7, a2-a6, a4) must agree.

The cases are the catalog's own generators (test/gen_*.py, loaded by the kit's cases.load_all), the stream
test_catalog.py draws (the same seed), every one of them.

FMP_SPLICE_PROGRAM=standalone runs the standalone FULL.PRG (atari/standalone/) in the spliced one's place, through the
same entries: there every byte of the original's code is ILLEGAL, so a C that read one, wrote one or jumped into one
differs or traps. The sinks (the bytes the original writes into its own code, splice.SELF_MODIFIED) are left out.

Both programs are loaded at LOAD_BASE, NOT at the Ghidra base 0x10000: at 0x10000 an absolute address
that never got its fixup (a constant used without FMP_ADDR, a dropped relocation) would hold the right
value by coincidence. Here it points 0x4000 off and the case fails. The generators move every address
inside the program by SHIFT; scratch inputs stay put.
"""
import os
import re
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parents[1]
sys.path.insert(0, str(RECREATE / "test"))
sys.path.insert(0, str(RECREATE))
sys.path.insert(0, str(HERE))
from target import FULL, PROFILE    # noqa: E402  FULL.PRG or EMBLEMES.TOS (FMP_SPLICE_TARGET)
if PROFILE is not FULL:             # the editor's harness binding, generators and catalog before the game's
    sys.path[:0] = [str(PROFILE.catalog_dir / "test"), str(PROFILE.catalog_dir)]

import harness                       # noqa: E402  (binds the kit to this project)
from recreate_kit import project     # noqa: E402
import emu                           # noqa: E402
import catalog                       # noqa: E402
import oracle_patches                # noqa: E402
import oracle_call                   # noqa: E402  the kit's loader at a chosen base (load_program)
from recreate_kit.batch import cases, progress  # noqa: E402
import splice                        # noqa: E402
import callsites                     # noqa: E402

ENDS = callsites.function_ends(splice.NAMES, splice.text_end())
ORIGINAL_BYTES = splice.ORIGINAL_PRG.read_bytes()

PROGRAM = os.environ.get("FMP_SPLICE_PROGRAM", "splice")
if PROGRAM == "standalone" and PROFILE is not FULL:
    raise SystemExit(f"FMP_SPLICE_PROGRAM=standalone is FULL.PRG's alone, not {PROFILE.program_name}'s")
SPLICE_DIR_VARIABLE = "FMP_SPLICE_DIR"
if PROGRAM == "standalone":
    sys.path.insert(0, str(HERE.parent / "standalone"))
    import standalone                # noqa: E402
    SPLICED_PRG, SPLICED_ELF, ELF_SECTION = standalone.BUILD / "FULL.PRG", standalone.BUILD / "standalone.elf", standalone.SECTION
elif PROGRAM == "splice":
    # FMP_SPLICE_DIR: a splice built elsewhere (splice.py --build; the kit's target mutants, project.toml [batch.target])
    SPLICED_PRG = Path(os.environ.get(SPLICE_DIR_VARIABLE, PROFILE.build)) / PROFILE.program_name
    SPLICED_ELF, ELF_SECTION = SPLICED_PRG.with_name("splice.elf"), ".splice"
else:
    raise SystemExit(f"FMP_SPLICE_PROGRAM={PROGRAM}: splice or standalone")
# the original's self-modifying code (splice.SELF_MODIFIED): the original writes it, the C does not -- left out of
# the comparison, for either program
SINKS = [(at, at + n) for at, (n, _) in splice.SELF_MODIFIED.items()]
LOAD_BASE = 0x14000                  # not the Ghidra base: see the module docstring
SHIFT = LOAD_BASE - splice.GHIDRA_TEXT
SCRATCH_FLOOR = 0x50000               # the lowest scratch buffer the generators place (project.toml's heap_base note)
A4 = PROFILE.a4                      # the program's small-data base at the Ghidra load, moved by the case's shift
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
# per function: every case -- or the first RECREATE_MAX_CASES (the kit's mutants' fast
# first pass; 0 or unset: all)
CASE_CAP = int(os.environ.get(cases.CASE_CAP_VARIABLE, "0"))
GENERATORS = cases.load_all()
DOORBELL_SYMBOL = "fmp_sched_doorbell"   # sched_target.c: the spliced C's wait sites and stops, rung for the oracle
# every catalog row: a spliced one entered at its original address (its jmp), an unspliced one at its stub (splice.STUBBED)
TESTED = [f for f in splice.STUBBED if f.name in GENERATORS]
# a function's cases split over pytest items by what each cost last time (progress.plan_items, build/progress/times):
# as many items as keep each near the kit's ITEM_BUDGET_SECONDS, the cases dealt longest first to the least loaded item;
# a function never measured keeps its generator's own `shards`, round-robin. The costs are read only when the run names
# its progress directory (make test, make calibrate): without one the split is the generators' own, the same in every
# worker even while another run rewrites the costs (xdist aborts when its workers collect different items).
# RECREATE_CASE_SHARDS=n overrides with n round-robin items (mutate.py: 1, the bare name). conftest.py orders the items
# for xdist's work stealing by ITEM_ESTIMATES. With the case cache every item reads the same drawn stream, so splitting
# costs no second draw
PROGRESS_DIR = progress.folder()
SHARDS_OVERRIDE = int(os.environ.get(cases.SHARDS_VARIABLE, "0"))


def _items(function):
    """[(param, cases in the item, estimated seconds or None)] for one function; a param is (function, case numbers)"""
    generator = GENERATORS[function.name]
    limit = cases.case_limit(generator, CASE_CAP)
    plan = progress.plan_items(None, function.name, SHARDS_OVERRIDE, limit) if SHARDS_OVERRIDE else \
        progress.plan_items(PROGRESS_DIR, function.name, generator.shards, limit)
    return [(pytest.param(function, tuple(numbers), id=progress.item_id(function.name, k, len(plan))), len(numbers), estimate)
            for k, (numbers, estimate) in enumerate(plan)]


ITEMS = [item for function in TESTED for item in _items(function)]
SPLICE_PARAMS = [param for param, _, _ in ITEMS]
ITEM_ESTIMATES = {param.id: estimate for param, _, estimate in ITEMS}   # conftest.py's order
progress.write_plan([(param.id, count, estimate) for param, count, estimate in ITEMS])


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
    symbols = splice.read_elf(SPLICED_ELF, ELF_SECTION)[3]
    # no doorbell when the link dropped it: C with no wait site or stop to ring it (the editor's first batches)
    doorbell = symbols.get(DOORBELL_SYMBOL, -SHIFT)
    # where the spliced program is entered: a spliced row at its jmp, an unspliced one at the stub nothing jumps to
    entries = {f.name: f.entry if f.splice else symbols[splice.stub_symbol(f)] for f in TESTED}
    loads = {}
    for shift in (SHIFT, 0):             # 0: for the generators that cannot move their cases (test_spliced_function)
        original = oracle_call.load_program(splice.ORIGINAL_PRG, splice.GHIDRA_TEXT + shift)
        if PROFILE is FULL:                                                # no copy protection, as the C
            original = bytes(oracle_patches.apply(bytearray(original), splice.GHIDRA_TEXT + shift))
        spliced = oracle_call.load_program(SPLICED_PRG, splice.GHIDRA_TEXT + shift)
        # the jmps (and in the standalone program, the code taken out): no run may write them. The sinks: both runs
        # write them, the original into its own code. From SPLICE_BASE on, the spliced program's memory is its C's own (its
        # code, its globals: the shadows, the doorbell), which the original never uses: all left out of the comparison
        own = range(splice.SPLICE_BASE + shift, end - SHIFT + shift)
        sinks = [range(lo + shift, hi + shift) for lo, hi in SINKS]
        jumps = _runs([a for a in range(own.start) if original[a] != spliced[a] and not any(a in r for r in sinks)])
        loads[shift] = original, spliced, (jumps, sinks, own), max(doorbell + shift, 0), entries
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
    original_base, spliced_base, (jumps, sinks, own), doorbell, entries = images[shift]
    seeds = {**SEEDS, **{register: INHERITED_SEED for register in INHERITED.get(function.entry, ())}}
    if function.regs:                                   # register glue: the arguments in registers, the rest stacked
        glue, stacked = cases.register_glue(function, args)
        seeds = {**seeds, **glue}
    else:
        stacked = cases.stack_bytes(function, args)
    assert not any(own.start <= a < own.stop for a in pokes if isinstance(a, int)), \
        f"{label}: a case input inside the spliced program's own memory, which the comparison leaves out"
    pokes, schedule = cases.split_schedule(pokes)       # a case's scheduled writes: the same on both programs
    stop = schedule.pop("case_stop", 0)                 # a case's own stop: the original's run ends at the entry, the
    pokes = {**pokes, emu.STACK_TOP + 4: stacked}      # spliced C's at its ring of it
    run_stop = stop or (function.stop + shift if function.stop else 0)   # a case's stop is shifted by its generator
    finals, regs_out = [], []
    for side, (base, bell, entry) in enumerate(((original_base, 0, function.entry), (spliced_base, doorbell, entries[function.name]))):
        image = bytearray(base)
        for address, data in pokes.items():
            image[address:address + len(data)] = data
        final, _, regs = emu.run(bytes(image), entry + shift, {"a4": A4 + shift, **seeds},
                                 max_insns=GENERATORS[function.name].max_insns * (SPLICED_INSNS_FACTOR if side else 1),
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
    # ...and what the chips see, off the image too: the ordered PSG accesses, the modeled hardware reads and every store
    # to hardware (the Shifter's video base, the MFP), as the retired host differential compared them (batch 131: no
    # case of this project waives an address, so both streams are compared whole). The scheduled waits' per-site
    # arrivals are not: on target the C polls memory itself (sched_target.c) and never arrives at the original's sites.
    for ledger in ("psg_events", "hw_events", "hw_writes"):
        assert o_regs[ledger] == s_regs[ledger], f"{label}: {ledger} differ: original {o_regs[ledger]}, splice {s_regs[ledger]}"
    if stop or function.stop:                         # ended mid-run (a case's stop, the halt): no registers, no result
        return
    end = ENDS.get(function.entry)                    # without one (last fn in names.txt), assume all are written
    written = callsites.written_by(ORIGINAL_BYTES, function.entry, end, splice.GHIDRA_TEXT) if end else set(SCRATCH)
    untouched = [r for r in SCRATCH if r not in written]
    # a kept register the ORIGINAL leaves changed on this case (hex_step's a6) is no contract its callers rely
    # on, so it is not held against the splice; every one the original keeps must be kept. a4 the same: every C function
    # keeps it, but two register-glue helpers the C never calls by their registers change it (parse_hex_digit's cursor,
    # blit_sprite_clipped's scratch) -- an out an original caller read, gone with those callers
    entered = {"a4": A4 + shift, **seeds}
    kept = [r for r in (*KEPT, "a4") if o_regs[r] == entered[r]]
    clobbered = [r for r in dict.fromkeys((*kept, *untouched, *function.outs)) if o_regs[r] != s_regs[r]]
    assert not clobbered, f"{label}: registers differ after the call: " + \
        ", ".join(f"{r} {o_regs[r]:#x} / {s_regs[r]:#x}" for r in clobbered)
    mask = 0xffffffff if function.returns_zero else catalog.RESULT_MASK[function.result]
    assert o_regs["d0"] & mask == s_regs["d0"] & mask, f"{label}: D0 original {o_regs['d0']:#x}, splice {s_regs['d0']:#x}"


@pytest.mark.parametrize("function, numbers", SPLICE_PARAMS)
def test_spliced_function(images, request, function, numbers):
    """the function's catalog cases (its stream: its seed), drawn at SHIFT; a generator
    that yields none there (it settles its scenes on the original at the Ghidra addresses) is drawn and run at shift 0
    instead. The stubs, the GCC code and the doorbell are verified the same; a program address the C spells without
    FMP_ADDR is not (it holds the right value at 0: the lint below reads the source for those)"""
    generator = GENERATORS[function.name]
    item = progress.Item(request.node.callspec.id, len(numbers))       # make progress
    try:
        seed, limit = cases.case_seed(function.name), cases.case_limit(generator, CASE_CAP)   # batch/suite.py's
        shift = SHIFT if cases.drawn(function.name, generator, seed, SHIFT, 1) else 0
        drawn = cases.drawn(function.name, generator, seed, shift, limit,                  # cached
                            on_case=lambda count: item.drawn_so_far(count, limit))
        wanted = set(numbers)
        mine = [(number, case) for number, case in enumerate(drawn) if number in wanted]
        item.running(len(mine))
        for number, (args, pokes) in mine:
            _run_both(images, shift, function, args, pokes, f"{function.name} case {number}: args {args}")
            item.case_done(number)
    finally:
        item.finish()


def test_every_function_has_cases():
    missing = [f.name for f in splice.STUBBED if f.name not in GENERATORS]
    assert not missing, f"catalog rows without a generator: {missing}"


# THE BARE-ADDRESS LINT. Loading at $14000 catches a program address the C spells without FMP_ADDR -- but not in the
# cases that run at shift 0 (above), which cover most of the top of the call tree. This reads the source instead: a
# hex literal in the program's range must be inside FMP_ADDR or FMP_AT (include/fmp_at.h), or name a wait / stop PC (*_PC: the sched calls apply
# FMP_ADDR themselves, atari/splice/sched_target.c), or be one of these, each a number rather than an address.
NOT_ADDRESSES = {("src/gfx.c", "0x10000u")}   # copy_160_byte_blocks: dbf's 65536 blocks for a count of 0
PROGRAM_LITERAL = re.compile(r"0x[12][0-9a-fA-F]{4}u?\b")


def test_no_bare_program_addresses():
    if PROFILE is not FULL:
        pytest.skip("the source lint runs with FULL.PRG's suite (one source tree)")
    bare = []
    for path in sorted([*(RECREATE / "src").glob("*.c"), *(RECREATE / "include").glob("*.h")]):
        for number, line in enumerate(path.read_text().splitlines(), 1):
            code = line.split("/*")[0].split("//")[0]
            for match in PROGRAM_LITERAL.finditer(code):
                before = code[:match.start()]
                named_pc = re.match(r"\s*#define\s+\w+_PC\s", code)
                # FMP_AT / EMB_AT: where a definition is pinned; FMP_ENTRY / FMP_TOKEN / FMP_DATA: FMP_ADDR's in the
                # pinned build
                if before.rstrip().endswith(("FMP_ADDR(", "FMP_AT(", "EMB_AT(", "EMB_SITE(", "FMP_ENTRY(", "FMP_TOKEN(", "FMP_DATA(")) \
                        or named_pc:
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
    if not PROFILE.whole_program:
        pytest.skip(f"{PROFILE.program_name} keeps original code running: reach.py's proof is FULL.PRG's")
    if not SPLICED_PRG.is_file():
        pytest.skip(f"{SPLICED_PRG} is missing: run `make splice`")
    import reach
    base, blob, relocations, _ = splice.read_elf(SPLICED_ELF, ELF_SECTION)
    roots = {splice.GHIDRA_TEXT} | reach.roots_in_code(relocations, blob, base, set(ENDS))
    spliced = {f.entry for f in splice.SPLICES}
    assert reach.reached(roots, spliced)[0] == {}, "the build's own proof: nothing reached"
    victim = catalog.BY_NAME["mouse_cursor_vbl"].entry   # a root: the C puts its entry in the VBL queue (FMP_ENTRY)
    seen, _ = reach.reached(roots, spliced - {victim})
    assert victim in seen, "reach.py did not report mouse_cursor_vbl once its entry was no longer patched"
