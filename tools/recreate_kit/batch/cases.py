"""Case generators for a project's catalog functions, and the glue that runs one case on either side.

A generator is `gen(rng, shift) -> iterable of (args, pokes)`: `args` the argument VALUES in the
catalog's layout order (an int per 'w' / 'l', a list of words for 'rest'), `pokes` {address: bytes}.
Addresses inside the program must already include `shift`; scratch addresses must not (world.py).
The same generator feeds suite.py (the C vs the original, on the host) and the project's splice test (the
spliced program vs the original, both on Musashi).

A busy-wait on a byte an interrupt writes is driven by the kit's scheduled-write model (sched.h): the
case puts the run's `schedule` and `wait_sites` (harness.differential's arguments) in `pokes` under
SCHEDULE and WAIT_SITES, and split_schedule takes them out again; a read of a seeded hardware register likewise
takes its byte from HW_SEED.

Register one with @case("name", count=N, poison=...): `count` cases per run, `poison` whether the
harness's attribution pass may run (not for a function that overwrites bytes it first reads, like a
list terminator), `max_insns` the oracle's instruction cap for a function that walks the whole board, `shards`
how many pytest items share a slow function's cases (suite.py: item k runs the cases numbered k, k + shards, ...,
so xdist spreads them over the cores). Each item takes the whole stream from `drawn`: drawn again by every item, or,
with the project's case cache (project.toml [batch] case_cache), drawn once and read by the others.
"""
import ctypes
import fcntl
import functools
import hashlib
import importlib
import os
import pickle
import pkgutil
import random
import struct
import zlib
from dataclasses import dataclass
from pathlib import Path

import catalog                                   # the project's (recreate/ is on sys.path)

from recreate_kit import project
from recreate_kit.batch.schema import ARG_BYTES, VARARGS

GENERATORS = {}
ARG_PUSH = {"w": ">h", "l": ">I"}


@dataclass(frozen=True)
class Generator:
    make: object
    count: int
    poison: bool
    max_insns: int
    shards: int


MAX_INSNS = 200_000                  # the oracle's instruction cap per case (emu.run's default)
CASE_CAP_VARIABLE = "RECREATE_MAX_CASES"   # mutate.py's fast first pass caps each function's cases; unset/0 = all
SHARDS_VARIABLE = "RECREATE_CASE_SHARDS"   # set: every function's shard count (mutate.py: 1, its mutants are the
                                           # parallel axis); unset/0 = each generator's own `shards`


def case(name, count=200, poison=True, max_insns=MAX_INSNS, shards=1):
    if name not in catalog.BY_NAME:
        raise KeyError(f"{name} is not in catalog.py")
    if not 1 <= shards <= count:
        raise ValueError(f"{name}: shards={shards} must be 1..count ({count})")

    def register(make):
        GENERATORS[name] = Generator(make, count, poison, max_insns, shards)
        return make
    return register


# THE CASE CACHE (project.toml [batch] case_cache = true). A generator that settles its cases with whole oracle runs
# costs minutes, and every shard of a sharded function used to draw the whole stream again. With the cache the drawn
# cases are kept in build/cases/, one file per (function, seed, shift), under a fingerprint of what that function's
# generation reads: its generator's module and every project module it imports (followed through their imports:
# catalog.py, world.py, the other batches' helpers), project.toml, names.txt, the program and every other file of its
# folder (the game's data files the generators stage), the kit's Python but for the modules that only run or report on
# cases (NOT_GENERATION), and the oracle library. Anything else changing is a miss and a fresh draw: an edit to one
# generator redraws the functions whose generators import it, not the whole cache (a single fingerprint over every
# file used to throw away 3.4 GB of settled cases at each kit edit, FMP 2026-12-07). The candidate (C) library
# is NOT in it -- which is why a project opts in only when no generator calls the C (so mutate.py's mutants reuse the
# cases too). The first shard to want a stream draws it under a lock while the others wait for the file.
CASE_CACHE_DIR = "build/cases"
KIT_DIR = Path(__file__).resolve().parents[1]
ORACLE_LIBRARY = KIT_DIR / "oracle" / "build" / "liboracle.so"
FINGERPRINT_DIGITS = 16                               # of the sha256, in the file name
# kit modules no generator's cases depend on: the batch loop's runners and reports, the off-line tools
NOT_GENERATION = {"batch/progress.py", "batch/mutate.py", "batch/batch_check.py", "batch/status_table.py",
                  "batch/suite.py", "guarded_image.py", "asm_twin.py", "oracle/isa_conformance.py", "oracle/tos_probe.py"}


def project_imports(path, roots):
    """`path` and every module under `roots` (folders) it imports, directly or through one another: the files whose
    text its generation can depend on. Imports are read from the source (ast), wherever they sit (a function's own
    `from gen_batch7 import ...` too): `import a.b` and `from a.b import c` find a/b.py or a/b/__init__.py (and a/b/c.py
    when c is a module), `from . import c` looks beside the importing file. A name with no file under the roots (the
    kit, the standard library) is left out."""
    import ast

    def files(base, dotted):
        """the module files `dotted` (a.b) names under `base`, its packages' __init__.py included"""
        found, folder = [], base
        for part in dotted.split(".") if dotted else []:
            if (folder / part / "__init__.py").is_file():
                found.append(folder / part / "__init__.py")
            elif (folder / f"{part}.py").is_file():
                found.append(folder / f"{part}.py")
                break
            folder = folder / part
        return found

    seen, todo = set(), [Path(path).resolve()]
    while todo:
        current = todo.pop()
        if current in seen:
            continue
        seen.add(current)
        for node in ast.walk(ast.parse(current.read_text(), str(current))):
            if isinstance(node, ast.Import):
                wanted = [(roots, alias.name) for alias in node.names]
            elif isinstance(node, ast.ImportFrom):
                bases = [current.parents[node.level - 1]] if node.level else roots
                module = node.module or ""
                wanted = [(bases, module)] + [(bases, f"{module}.{alias.name}".lstrip(".")) for alias in node.names]
            else:
                continue
            for bases, dotted in wanted:
                for base in bases:
                    found = files(base, dotted)
                    if found:
                        todo.extend(p.resolve() for p in found)
                        break
    return seen


@functools.lru_cache(maxsize=None)
def generation_fingerprint(generator_file=None):
    """a hash of everything one generator's cases depend on: `generator_file`'s module and the project modules it
    imports (every project module when None), and the rest listed above (the case cache's key)"""
    config = project.current()
    roots = [config.dir / "test", config.dir]
    if generator_file is None:
        paths = sorted(config.dir.glob("*.py")) + sorted((config.dir / "test").glob("*.py"))
    else:
        paths = sorted(project_imports(generator_file, roots) | {(config.dir / "catalog.py").resolve()})
    paths += sorted(p for p in KIT_DIR.rglob("*.py") if "test" not in p.relative_to(KIT_DIR).parts
                    and p.relative_to(KIT_DIR).as_posix() not in NOT_GENERATION)
    paths += sorted(p for p in config.prg.parent.iterdir() if p.is_file())          # the program and the game's data
    paths += [config.dir / project.CONFIG_NAME, config.names, ORACLE_LIBRARY]
    digest = hashlib.sha256()
    for path in paths:
        digest.update(str(path.relative_to(path.anchor)).encode() + b"\0" + path.read_bytes() + b"\0")
    return digest.hexdigest()[:FINGERPRINT_DIGITS]


def drawn(name, generator, seed, shift, limit, on_case=None):
    """the generator's first `limit` cases for `seed` and `shift`: drawn here, or read from the case cache when the
    project keeps one (see above). Never more than `limit` is drawn: a generator's later cases may only exist under
    conditions the caller never asks for (FMP's human_deploy pins, drawn at the splice's shift, would redraw for ever),
    and a settled case costs minutes. A cached stream records how far it was drawn and whether the generator ran out;
    a request it cannot serve draws the stream again, to the new limit. `on_case(n)` follows a draw case by case (a
    progress line: batch/progress.py); a stream read from the cache calls it not at all."""
    if not getattr(project.current().batch, "case_cache", False):
        return _take(generator.make(random.Random(seed), shift), limit, on_case)
    folder = project.current().dir / CASE_CACHE_DIR
    folder.mkdir(parents=True, exist_ok=True)
    stream_name = f"{name}-{seed:08x}-{shift:x}"
    path = folder / f"{stream_name}-{generation_fingerprint(_source_file(generator))}.pickle"
    with open(folder / f"{stream_name}.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)              # one shard draws, the others wait and then read
        stored = _read(path)
        if stored is None or (len(stored["cases"]) < limit and not stored["ended"]):
            taken = _take(generator.make(random.Random(seed), shift), limit, on_case)
            stored = {"cases": taken, "ended": len(taken) < limit}
            partial = path.with_suffix(f".{os.getpid()}.part")
            partial.write_bytes(pickle.dumps(stored, protocol=pickle.HIGHEST_PROTOCOL))
            partial.replace(path)
            for stale in folder.glob(f"{stream_name}-*.pickle"):   # the same stream under an older fingerprint
                if stale != path:
                    stale.unlink()
        return stored["cases"][:limit]


def _source_file(generator):
    """the file that defines a generator's `make` (its module), or None when it has none (then every project module
    counts)"""
    import inspect
    try:
        return str(Path(inspect.getsourcefile(generator.make)).resolve())
    except (TypeError, OSError):
        return None


def _read(path):
    """a cached stream ({"cases", "ended"}), or None when there is none or it does not read back whole"""
    try:
        stored = pickle.loads(path.read_bytes())
    except FileNotFoundError:
        return None
    except (EOFError, pickle.UnpicklingError, ValueError):
        return None
    return stored if isinstance(stored, dict) and {"cases", "ended"} <= stored.keys() else None


def _take(stream, limit, on_case=None):
    """the first `limit` cases of a stream, drawing none past them (a settled case can cost minutes); `on_case(n)`
    told after each, n the count so far"""
    taken = []
    if limit <= 0:
        return taken
    for case_drawn in stream:
        taken.append(case_drawn)
        if on_case is not None:
            on_case(len(taken))
        if len(taken) == limit:
            break
    return taken


def in_shard(number, shard, shards):
    """case `number` belongs to shard `shard` of `shards` (suite.test_function skips the others)"""
    return number % shards == shard


def shard_plan(name, generator, override=0):
    """[(shard, shards, test id)] for one function: `override` (SHARDS_VARIABLE; capped at the case count) or the
    generator's own `shards`. The id is progress.item_id's (the bare name when there is one shard)."""
    from recreate_kit.batch.progress import item_id
    shards = min(override, generator.count) if override else generator.shards
    return [(shard, shards, item_id(name, shard, shards)) for shard in range(shards)]


def case_seed(name):
    """a function's case stream seed: every suite draws the same cases for it (the cache serves them all)"""
    return zlib.crc32(name.encode())


def case_limit(generator, cap):
    """how many of a generator's cases a run asks for: all of them, or the first `cap` (CASE_CAP_VARIABLE) when set"""
    return min(generator.count, cap) if cap else generator.count


SCHEDULE, WAIT_SITES = "schedule", "wait_sites"   # the pokes keys of a case's scheduled writes
HW_SEED = "hw_seed"                              # ...and of its seeded hardware bytes ({address: byte})
DECLARED_CALL = "declared_call"                  # ...and of its declared call ({trap, function, words, result}; os.h)
PSG_SEED = "psg_seed"                            # ...and of the YM2149 registers its direct-port reads are served
STOP = "case_stop"                               # ...and of its own stop PC (sched.h, "a CASE'S OWN STOP")


def split_schedule(pokes):
    """(pokes without the schedule, hardware, PSG, declared-call and stop keys, {schedule, wait_sites, hw_seed,
    psg_seed, declared_call, case_stop} for harness.differential)"""
    schedule = {key: pokes[key] for key in (SCHEDULE, WAIT_SITES, HW_SEED, PSG_SEED, DECLARED_CALL, STOP) if key in pokes}
    return {key: value for key, value in pokes.items() if key not in schedule}, schedule


def load_all():
    """Import every test/gen_*.py of the bound project so its @case registrations run."""
    here = project.current().dir / "test"
    for module in pkgutil.iter_modules([str(here)]):
        if module.name.startswith("gen_"):
            importlib.import_module(module.name)
    return GENERATORS


def signed16(value):
    return ((value + 0x8000) & 0xffff) - 0x8000


def check_arity(function, args):
    """A case must give exactly the catalog's arguments: zip() below would drop the extra ones silently."""
    if len(args) != len(function.args):
        raise ValueError(f"{function.name}: the case gives {len(args)} arguments, the catalog lists {len(function.args)}")


def stack_bytes(function, args):
    """The original's C arguments as it finds them on the stack (first argument lowest)."""
    check_arity(function, args)
    return _pushed(function.args, args)


def _pushed(kinds, args):
    out = b""
    for kind, value in zip(kinds, args):
        if kind in VARARGS:
            out += b"".join(struct.pack(">H", v & 0xffff) for v in value)
        else:
            out += struct.pack(ARG_PUSH[kind], signed16(value) if kind == "w" else value & 0xffffffff)
    return out


def register_glue(function, args):
    """A register-glue routine's arguments: ({register: value}, the stack bytes). `regs` lists one register per
    argument; None leaves that argument on the stack, in order (FMP's human_turn: a word pushed, then the caller's
    d4 / d5 that it hands its callee untouched). No varargs: c_arguments places `rest_at` past every fixed argument."""
    check_arity(function, args)
    named = [reg for reg in function.regs if reg is not None]
    if len(function.regs) != len(function.args):
        raise ValueError(f"{function.name}: regs names {len(function.regs)} registers for {len(function.args)} arguments")
    if any(not reg for reg in named) or len(set(named)) != len(named):
        raise ValueError(f"{function.name}: regs {function.regs}: each entry a distinct register name, or None")
    if any(kind in VARARGS for kind in function.args):
        raise ValueError(f"{function.name}: a register-glue routine takes no varargs words")
    regs = {reg: value & 0xffffffff for reg, value in zip(function.regs, args) if reg is not None}
    stacked = [(kind, value) for kind, reg, value in zip(function.args, function.regs, args) if reg is None]
    return regs, _pushed([kind for kind, _ in stacked], [value for _, value in stacked])


_CTYPE = {"w": ctypes.c_int16, "l": ctypes.c_uint32, "rest": ctypes.POINTER(ctypes.c_uint16), "rest_at": ctypes.c_uint32}
_RESTYPE = {None: None, "w": ctypes.c_int16, "l": ctypes.c_uint32}


def bind(lib, function):
    """The candidate's entry point with its ctypes signature (image first)."""
    fn = getattr(lib, function.symbol or function.name)
    fn.argtypes = [ctypes.POINTER(ctypes.c_uint8)] + [_CTYPE[k] for k in function.args]
    if function.outs:                            # the further result registers, through a trailing array
        fn.argtypes.append(ctypes.POINTER(ctypes.c_uint32))
    fn.restype = _RESTYPE[function.result] if not function.returns_zero else None
    return fn


def c_arguments(function, args):
    check_arity(function, args)
    import emu                                   # the kit's (project.load put oracle/ on sys.path)
    out, at = [], emu.STACK_TOP + 4              # where both put the original's arguments
    for kind, value in zip(function.args, args):
        if kind == "rest_at":
            out.append(at)                       # the words' image address, after the fixed arguments
        elif kind == "rest":
            out.append((ctypes.c_uint16 * max(1, len(value)))(*[v & 0xffff for v in value]))
        elif kind == "w":
            out.append(signed16(value))
        else:
            out.append(value & 0xffffffff)
        at += ARG_BYTES.get(kind, 0)
    return out
