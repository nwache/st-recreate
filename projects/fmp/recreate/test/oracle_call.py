"""The ORIGINAL function, called from a generator: the value or the memory a case is built from.

A generator that needs an answer (the hex under a screen point, a path, whether a landing site is taken) asks the
original on the Musashi core, never the reconstruction. Two reasons: a case shaped by the C would let a mutant shape
its own cases (docs/gotchas.md), and the C stops being callable from Python once it is compiled for the 68000 only
(the native rewrite, STATUS.md). The function runs with the original's calling convention from the catalog row:
arguments on the stack as the original pushes them, or in the registers a glue row names.

THE SHIFT. A case drawn for the splice test moves every program address by its shift (the program loads 0x4000 up
there, atari/splice/test_splice.py), its scratch buffers staying put. A question about such a case is asked of the
original loaded at the same shifted base (`shift=`): it then reads the case's globals, and the program pointers inside
them, where the case put them. Asked at the Ghidra addresses instead, it answers about a different scene (FMP
2026-12-07: handle_hotkeys' easter-egg forecast read the random state 0x4000 below the case's and spun on a key
release the case never scheduled; human_deploy's pins never finished, so their draw never ended).
"""
import functools

import catalog
import emu  # noqa: E402  (on the path once harness is imported)
import harness
import loader
import oracle_patches
from recreate_kit import project
from recreate_kit.batch import cases
from recreate_kit.batch.cases import HW_SEED, PSG_SEED

CALL_INSNS = 20_000_000                # a generous cap: the move graphs and path searches are the longest
# out-parameters: two words where the original stores what a C caller takes by pointer (screen_to_hex's column and
# row). Above the program and its undeclared globals (to $2BB50), below the generators' scratch and the heap
OUT_WORDS = 0x4ff00
WORD_BYTES = 2


def load_program(prg, base):
    """the bytes of `prg` loaded and relocated at `base` by the kit's loader, in its flat image"""
    saved = loader.LOAD_BASE, loader.PROGRAM_END
    loader.LOAD_BASE = base
    try:
        return bytes(loader.load_image(prg))
    finally:
        loader.LOAD_BASE, loader.PROGRAM_END = saved    # the harness vets its fixed regions against these


@functools.lru_cache(maxsize=4)
def _base(shift):
    """the original's image at the Ghidra addresses moved by `shift`, its copy protection patched out (harness.py)"""
    if not shift:
        return bytes(harness.make_image())
    base = project.current().load_base + shift
    return bytes(oracle_patches.apply(bytearray(load_program(project.current().prg, base)), base))


def case_image(pokes=None, shift=0):
    """a fresh image of the original loaded at `shift` (see above), with the integer keys of `pokes` written in"""
    pokes = {k: v for k, v in (pokes or {}).items() if isinstance(k, int)}
    if not shift:
        return harness.make_image(pokes)                 # its pokes vetted by the harness
    memory = bytearray(_base(shift))
    for address, data in pokes.items():
        memory[address:address + len(data)] = data
    return memory


def run(name, args=(), image=None, pokes=None, max_insns=CALL_INSNS, shift=0, **options):
    """(the final image as bytes, the registers) after the original `name` ran on `image` (or on a fresh image with
    `pokes`, its integer keys), with `args` as its catalog row types them, the program loaded at `shift` (see above;
    an `image` given must have been made at the same shift); `options` go to emu.run (a schedule, its wait sites,
    the hardware seeds)"""
    function = catalog.BY_NAME[name]
    memory = bytearray(case_image(pokes, shift) if image is None else image)
    regs = {register: value + shift for register, value in project.current().batch.entry_regs.items()}   # a4
    if function.regs:
        glue, stacked = cases.register_glue(function, args)
        regs.update(glue)
    else:
        stacked = cases.stack_bytes(function, args)
    memory[emu.STACK_TOP + 4:emu.STACK_TOP + 4 + len(stacked)] = stacked
    final, _, out = emu.run(bytes(memory), function.entry + shift, regs, max_insns=max_insns, **options)
    return final, out


def arrivals(name, args, pokes, schedule, sites, max_insns):
    """{site: arrivals} on the original's run of a case (its pokes, hardware and PSG seeds, under `schedule`, counting
    at `sites`), or None when the run is refused for anything but a store that never came due -- which the caller then
    drops from its schedule. The case's own settling is the original's, never the C's: under mutate.py the C is the
    mutant, and a scratch run of it would drop exactly the scripts that tell it apart (docs/gotchas.md)"""
    try:
        _, out = run(name, args, pokes=pokes, max_insns=max_insns, schedule=schedule, wait_sites=sites,
                     hw_seed=pokes.get(HW_SEED), psg_seed=pokes.get(PSG_SEED))
        return dict(zip(sites, out["sched_site_arrivals"]))
    except RuntimeError as refusal:
        if not only_unused_stores(refusal):
            return None
    return {pc: emu._LIB.osh_sched_site_arrivals(i) for i, pc in enumerate(sites)}


def only_unused_stores(refusal):
    """is the oracle's refusal for a schedule entry that never came due, and for nothing else? (emu.run joins every
    cause it found with "; also,"; a run that hit the instruction cap says "did not reach", and its message names
    unused entries too)"""
    message = str(refusal)
    return "never came due" in message and not any(cause in message for cause in ("did not reach", "has no model",
                                                                                     "; also,"))


def _masked(function, out):
    """d0 masked to the catalog row's result width, a word sign-extended"""
    value = out["d0"] & catalog.RESULT_MASK[function.result]
    return value - 0x10000 if function.result == "w" and value & 0x8000 else value


def result(name, args=(), image=None, pokes=None, max_insns=CALL_INSNS, shift=0):
    """the original's d0 for the call, masked to the catalog row's result width (a word sign-extended)"""
    _, out = run(name, args, image, pokes, max_insns, shift)
    return _masked(catalog.BY_NAME[name], out)


def into(memory, name, args=(), max_insns=CALL_INSNS, shift=0):
    """the original `name` run on `memory` (a bytearray image made at `shift`), which then holds the final image (the
    stack scratch too); its d0 as result() gives it"""
    final, out = run(name, args, memory, max_insns=max_insns, shift=shift)
    memory[:] = final
    return _masked(catalog.BY_NAME[name], out)


def hex_at_screen(x, y, strip_origin, image=None, pokes=None, shift=0):
    """(column, row) of the hex under screen point (x, y): the original's screen_to_hex, its two words read back"""
    final, _ = run("screen_to_hex", (x, y, OUT_WORDS, OUT_WORDS + WORD_BYTES, strip_origin), image, pokes, shift=shift)
    return tuple(int.from_bytes(final[at:at + WORD_BYTES], "big", signed=True)
                 for at in (OUT_WORDS, OUT_WORDS + WORD_BYTES))
