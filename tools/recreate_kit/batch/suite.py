"""The catalog suite: every catalog function's C against the original on its generated cases, plus the checks
that keep the catalog, names.txt, STATUS.md and the sources in step.

A project collects it with a two-line test module (its kit binding first):

    import harness                                   # binds the kit to this project
    from recreate_kit.batch.suite import *           # noqa: F401,F403

One test per function (so `make test`'s xdist workers spread them), or `shards` tests for a slow one
(cases.py: test k of n runs cases k, k + n, ...), each running the generator's `count` cases through the
differential harness: memory compared byte for byte, D0 at the catalog's result width,
the `outs` registers in full, and the poison attribution pass where the generator allows it.
"""
import ctypes
import os
import random
import re
import zlib

import pytest

import catalog                                       # the project's
import emu
from recreate_kit import project
from recreate_kit.batch import cases, status_table
from recreate_kit.batch.schema import RESULT_MASK
from recreate_kit.harness import _lib, differential, report

CASE_CAP = int(os.environ.get(cases.CASE_CAP_VARIABLE, "0"))
SHARDS = int(os.environ.get(cases.SHARDS_VARIABLE, "0"))   # 0: each generator's own
ARGS = emu.STACK_TOP + 4                             # where the original finds its stack arguments
BATCH = project.current().batch
GENERATORS = cases.load_all()
TESTED = [f for f in catalog.FUNCTIONS if f.name in GENERATORS]
# the sharded (slow) functions first: xdist hands items out in this order, and a long one started last ends the run late
SHARD_PARAMS = sorted((pytest.param(function, shard, shards, id=test_id) for function in TESTED
                       for shard, shards, test_id in cases.shard_plan(function.name, GENERATORS[function.name], SHARDS)),
                      key=lambda param: -param.values[2])
# `image + BASE + (uint32_t)((int32_t)i * 2)` adds BASE to the pointer, then 0xfffffffe for i = -1: on the
# 32-bit ST that wraps back to BASE - 2, on a 64-bit host it is 4 GB past the image. Sum the address first.
SPLIT_SIGNED_SUM = re.compile(r"image \+ [A-Za-z_][A-Za-z_0-9]* \+ \(uint32_t\)\((?:\(int32_t\)|int32_t\))")


def halted():
    """the candidate reached the game's hang in its last run (the project's halt_flag; host only)"""
    return BATCH.halt_flag is not None and ctypes.c_int.in_dll(_lib, BATCH.halt_flag).value != 0


def run_case(function, args, pokes, poison, label, max_insns=cases.MAX_INSNS):
    fn = cases.bind(_lib, function)
    c_args = cases.c_arguments(function, args)
    pokes, schedule = cases.split_schedule(pokes)
    if function.regs:                            # register glue: the arguments in registers, the rest (None) stacked
        regs, stacked = cases.register_glue(function, args)
        if stacked:
            pokes = {**pokes, ARGS: stacked}
    else:
        regs = {}
        pokes = {**pokes, ARGS: cases.stack_bytes(function, args)}
    outs = (ctypes.c_uint32 * len(function.outs))()
    extra = (outs,) if function.outs else ()
    diffs, info = differential(function.entry, {**BATCH.entry_regs, **regs, "_pokes": pokes},
                               lambda lib, buf: fn(buf, *c_args, *extra), poison=poison, max_insns=max_insns,
                               stop_pc=function.stop, irq_sr=BATCH.irq_entry_sr if function.irq else None, **schedule)
    assert not diffs, f"{label}\n{report(diffs[:12])}"
    if cases.STOP in schedule:                   # stopped at the case's own stop: no result, no out registers yet
        return
    for register, value in zip(function.outs, outs):
        assert info["regs"][register] == value, f"{label}: {register} original {info['regs'][register]:#x}, candidate {value:#x}"
    mask = RESULT_MASK[function.result]
    if function.returns_zero:
        assert info["regs"]["d0"] == 0, f"{label}: the original returns 0, got {info['regs']['d0']:#x}"
    elif mask and not (function.stop and halted()):   # stopped at the hang: the original never returns a result
        assert info["regs"]["d0"] & mask == (info["ret"] or 0) & mask, \
            f"{label}: D0 original {info['regs']['d0'] & mask:#x}, candidate {(info['ret'] or 0) & mask:#x}"


@pytest.mark.parametrize("function, shard, shards", SHARD_PARAMS)
def test_function(function, shard, shards):
    generator = GENERATORS[function.name]
    rng = random.Random(zlib.crc32(function.name.encode()))
    for number, (args, pokes) in enumerate(generator.make(rng, 0)):  # every shard draws the whole stream
        if number >= (min(generator.count, CASE_CAP) if CASE_CAP else generator.count):
            break
        if not cases.in_shard(number, shard, shards):
            continue
        run_case(function, args, pokes, generator.poison, f"{function.name} case {number}: args {args}",
                 generator.max_insns)


def test_every_catalog_function_has_cases():
    missing = [f.name for f in catalog.FUNCTIONS if f.name not in GENERATORS]
    assert not missing, f"no generator for {missing}"


def test_catalog_names_are_names_txt_names():
    """names.txt is the source of truth: each catalog entry must carry the fn name at its address."""
    with open(project.current().names) as names_txt:
        names = {int(line.split()[1], 16): line.split()[2] for line in names_txt if line.startswith("fn ")}
    wrong = {f.name: names.get(f.entry) for f in catalog.FUNCTIONS if names.get(f.entry) != f.name}
    assert not wrong, f"catalog name -> names.txt name at the same address: {wrong}"


def test_status_catalog_section_is_current():
    assert status_table.is_current(), "STATUS.md's catalog section is stale: run `make status`"


def test_no_signed_offset_added_to_the_pointer_separately():
    source_dir = project.current().dir / "src"
    found = [f"{path.name}:{number}: {line.strip()}" for path in sorted(source_dir.glob("*.c"))
             for number, line in enumerate(path.read_text().splitlines(), 1) if SPLIT_SIGNED_SUM.search(line)]
    assert not found, "sum the address before adding it to image:\n" + "\n".join(found)
