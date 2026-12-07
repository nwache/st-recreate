"""Bind one project's ``recreate/`` directory to the shared kit.

The kit's oracle modules (``loader``, ``emu``) are plain top-level modules living in
``recreate_kit/oracle/``, so every existing ``import emu`` / ``from loader import …`` keeps
working. They carry no game constants of their own: ``load()`` reads the project's
``project.toml``, rebinds ``loader.LOAD_BASE`` / ``loader.IMAGE_SIZE``, and only then may
``emu`` be imported (it derives its stack constants from ``loader.IMAGE_SIZE`` at import time).

Call it before importing anything from the kit:

    sys.path.insert(0, str(<reverse>/"tools"))
    from recreate_kit import project
    project.load(<path to projects/<game>/recreate>)
"""
import os
import sys
from pathlib import Path
from types import SimpleNamespace

from . import os_map           # the poked-input block's extent, importable with nothing built

try:
    import tomllib                     # stdlib from Python 3.11
except ImportError:                    # 3.10 and older: the same parser, pre-stdlib
    import tomli as tomllib

KIT = Path(__file__).resolve().parent
ORACLE = KIT / "oracle"
CONFIG_NAME = "project.toml"
# The candidate .so to load instead of project.toml's `lib` (relative to the recreate/ dir, or absolute):
# batch/mutate.py builds each mutant into its own variant .so so that several mutants run at once.
LIB_OVERRIDE_VARIABLE = "RECREATE_LIB"

_CONFIG = None


def _bool_flag(raw, key, recreate_dir):
    """An optional project.toml flag that must be a real TOML boolean; False when absent.

    These flags waive safety checks, and every non-empty TOML string is truthy in Python — so
    ``tos_malloc_unused = "false"`` would silently *enable* the waiver it was written to disable.
    Refuse anything that is not a bool rather than interpret it.
    """
    if key not in raw:
        return False
    value = raw[key]
    if not isinstance(value, bool):
        raise TypeError(f"{recreate_dir / CONFIG_NAME}: `{key}` must be a TOML boolean "
                        f"(true/false), not {type(value).__name__} {value!r} — it waives a safety "
                        f"check, and a quoted value would be read as true")
    return value


def _heap_base(raw, recreate_dir):
    """The optional ``heap_base`` address, or None when absent (= the kit's own default).

    Where the modeled Malloc arena starts, for a project whose program covers the kit's default
    0x20000 — see "the Malloc arena's base" in ``include/os.h``. None rather than the default itself
    because the default is C's (``OS_HEAP_BASE_DEFAULT``, mirrored in ``oracle/emu.py``, which this
    module cannot import: ``emu`` imports *it*). ``emu`` resolves the two.

    Only the shape is checked here; whether the address is a legal PLACE — clear of the program and
    of the model's other fixed regions — is ``harness._vet_os_memory_map``'s question, because only
    it knows where the program ends. Odd is refused because a Malloc block base is handed straight
    to 68000 code, which takes a word from it: an odd arena would make every allocating run an
    address error on real hardware while the model, which emulates none, ran on regardless.
    """
    key = "heap_base"
    if key not in raw:
        return None
    value = raw[key]
    if not isinstance(value, int) or isinstance(value, bool):
        raise TypeError(f"{recreate_dir / CONFIG_NAME}: `{key}` must be an integer address "
                        f"(e.g. 0x30000), not {type(value).__name__} {value!r}")
    if value <= 0 or value % 2:
        raise ValueError(f"{recreate_dir / CONFIG_NAME}: `{key}` is {value:#x}; the Malloc arena's "
                         f"base must be a positive EVEN address — 68000 code reads words from the "
                         f"block it is handed")
    return value


STACK_SCRATCH_DEFAULT = 0x400     # mirrored as emu.STACK_SCRATCH's default
STACK_GUARD_SPAN = 0xF00          # emu's guard span: the scratch allowance must leave some of it


def _stack_scratch(raw, recreate_dir):
    """The optional ``stack_scratch`` byte count, or None when absent (= the kit's 0x400).

    How far below the stack top a run's call frames may legitimately write before the harness takes
    a write in the stack-guard band for hidden program output (``harness.differential``). A project
    whose call chains nest big frames deeper than the default sets it; the rest of the guard span
    below stays the tripwire, so it must be even, positive and below ``STACK_GUARD_SPAN``.
    """
    key = "stack_scratch"
    if key not in raw:
        return None
    value = raw[key]
    if not isinstance(value, int) or isinstance(value, bool):
        raise TypeError(f"{recreate_dir / CONFIG_NAME}: `{key}` must be an integer byte count "
                        f"(e.g. 0x800), not {type(value).__name__} {value!r}")
    if value <= 0 or value % 2 or value >= STACK_GUARD_SPAN:
        raise ValueError(f"{recreate_dir / CONFIG_NAME}: `{key}` is {value:#x}; it must be a positive "
                         f"even count below the {STACK_GUARD_SPAN:#x}-byte guard span, which it "
                         f"would otherwise leave without a tripwire")
    return value


def _heap_limit(raw, recreate_dir):
    """The optional ``heap_limit`` address — the first address the arena may NOT reach — or None.

    ``heap_base`` says where the arena starts; this says where it must stop. Absent means the kit's
    own ceiling, the resolved ``emu.OS_FS_TABLE`` (``emu`` resolves the two, as it does for the
    base). A project sets it when the free window above its program is narrower than that — because
    its own scratch map, or a region its cases poke, sits below the table.

    Only the shape is checked here: whether the value leaves the arena any room at all is
    ``harness._vet_os_memory_map``'s question, since only it knows where the base ended up.
    """
    key = "heap_limit"
    if key not in raw:
        return None
    value = raw[key]
    if not isinstance(value, int) or isinstance(value, bool):
        raise TypeError(f"{recreate_dir / CONFIG_NAME}: `{key}` must be an integer address "
                        f"(e.g. 0x90000), not {type(value).__name__} {value!r}")
    if value <= 0:
        raise ValueError(f"{recreate_dir / CONFIG_NAME}: `{key}` is {value}; the first address the "
                         f"Malloc arena may not reach must be a positive address")
    return value


def _fs_base(raw, recreate_dir):
    """The optional ``fs_base`` address — the staged-file TABLE's base — or None when absent.

    The staging area follows a fixed ``os_map.OS_FS_STAGING_OFFSET`` above it, so this one key
    places the whole window; the mechanism is in ../README.md, "The staged-file window is the second
    region a project places". A project sets it when the window's default place leaves too little
    room below the stack guard for the files its boot opens — Flying Shark's opens eight totalling
    288,551 bytes, which the default 258,048-byte window cannot hold.

    None rather than the default itself, for ``_heap_base``'s reason: the default is C's
    (``OS_FS_TABLE_DEFAULT``, mirrored in ``os_map``), and ``emu`` resolves the two.

    Only the shape is checked here; whether the address is a legal PLACE — clear of the program, of
    the poked-input block and of the stack guard — is ``harness._vet_os_memory_map``'s question,
    because only it knows where the program ends. Odd is refused because every field of a table entry
    is a longword the model reads and writes through ``wr32``/``be32``, and 68000 code handed a
    staged file's address takes words from it.
    """
    key = "fs_base"
    if key not in raw:
        return None
    value = raw[key]
    if not isinstance(value, int) or isinstance(value, bool):
        raise TypeError(f"{recreate_dir / CONFIG_NAME}: `{key}` must be an integer address "
                        f"(e.g. 0xb7000), not {type(value).__name__} {value!r}")
    if value <= 0 or value % 2:
        raise ValueError(f"{recreate_dir / CONFIG_NAME}: `{key}` is {value:#x}; the staged-file "
                         f"table's base must be a positive EVEN address — every field of an entry "
                         f"is a longword, and 68000 code reads words out of the bytes it serves")
    return value


def _program_data_ranges(raw, recreate_dir, poked_input_unused):
    """``poked_input_program_data`` as a tuple of ``(lo, hi)`` half-open ranges; empty when absent.

    Each entry is ``[address, length]`` naming bytes inside the harness-poked input block that are
    THIS PROGRAM's own data — a game variable that happens to share an address with the model's
    state. Declaring one lets ``harness.make_image`` seed it; it does not let a trap serve it, which
    ``emu._vet_no_poked_input_read`` still refuses on every run.

    Every shape is checked rather than interpreted, for ``_bool_flag``'s reason: this relaxes a
    safety check, and a malformed entry that silently declared the wrong span would let a poke land
    on the model's own state with nothing to say so. A range outside the block is refused too — the
    guard it relaxes only ever fires inside the block, so such an entry means the author has the
    wrong address rather than a wider permission.
    """
    key = "poked_input_program_data"
    if key not in raw:
        return ()
    if not poked_input_unused:
        raise ValueError(f"{recreate_dir / CONFIG_NAME}: `{key}` declares bytes inside the "
                         f"harness-poked input block, which is only a question at all for a project "
                         f"whose program covers that block — and such a project must set "
                         f"`tos_poked_input_unused`. Set it, with its evidence, or drop this.")
    ranges = []
    for entry in raw[key]:
        if not (isinstance(entry, list) and len(entry) == 2
                and all(isinstance(field, int) and not isinstance(field, bool) for field in entry)):
            raise TypeError(f"{recreate_dir / CONFIG_NAME}: every `{key}` entry is "
                            f"[address, length], two integers — not {entry!r}")
        address, length = entry
        if length <= 0:
            raise ValueError(f"{recreate_dir / CONFIG_NAME}: `{key}` entry at {address:#x} has "
                             f"length {length}; a range declares bytes, so it must be positive")
        if not (os_map.OS_CON_PENDING <= address
                and address + length <= os_map.OS_POKE_BLOCK_END):
            raise ValueError(
                f"{recreate_dir / CONFIG_NAME}: `{key}` entry [{address:#x}, {length}] is not "
                f"inside the poked-input block ({os_map.OS_CON_PENDING:#x}.."
                f"{os_map.OS_POKE_BLOCK_END - 1:#x}). It would relax nothing — that block is the "
                f"only place the guard fires — so the address is wrong.")
        fields = os_map.poked_input_fields_touched(address, length)
        if len(fields) > 1:
            raise ValueError(
                f"{recreate_dir / CONFIG_NAME}: `{key}` entry [{address:#x}, {length}] spans "
                f"{len(fields)} of the model's own fields ({', '.join(fields)}). A declaration says "
                f"'these bytes are MY program's data, not the model's', and that is a claim about "
                f"ONE variable — a span covering several is almost always a whole-block waiver "
                f"written as a range, which gives up every trap's staging area at once and can "
                f"never be justified byte by byte. Declare one field's worth at a time.")
        for lo, hi in ranges:
            if address < hi and lo < address + length:
                raise ValueError(
                    f"{recreate_dir / CONFIG_NAME}: `{key}` entry [{address:#x}, {length}] overlaps "
                    f"the earlier [{lo:#x}, {hi - lo}]. Two declarations of one byte are two claims "
                    f"about it, and nothing here can say which was meant — merge them.")
        ranges.append((address, address + length))
    return tuple(ranges)


TRAP_SAVE_BAND_MAX = 64      # bytes: a band parks a few registers, never a buffer


def _trap_save_bands(raw, recreate_dir):
    """``trap_save_bands`` as a tuple of ``(lo, hi)`` half-open ranges; empty when absent.

    Each entry is ``[address, length]`` naming bytes where the ORIGINAL's glue parks call-local state --
    registers around a ``trap`` (Full Metal Planète's three stubs store a1, a2 and their return address at
    $2A60C), or a cursor into its caller's stack frame (its gprintf's argument pointer at $272A6) -- that
    nothing but the same glue, within the same call, reads back. A reconstruction that reaches TOS through
    the kit's model never runs the glue, so it never writes them; ``harness.differential`` leaves
    the declared bands out of both byte compares (the plain one and the attribution pass). It is a
    claim about the program the project.toml must justify, which is why every shape is checked
    rather than interpreted and a band is capped at TRAP_SAVE_BAND_MAX bytes: a register save is a
    handful of longwords, and a wider band would be a buffer -- program output -- given up.
    """
    key = "trap_save_bands"
    if key not in raw:
        return ()
    if not isinstance(raw[key], list):
        raise TypeError(f"{recreate_dir / CONFIG_NAME}: `{key}` is a list of [address, length] entries, "
                        f"not {type(raw[key]).__name__} {raw[key]!r}")
    bands = []
    for entry in raw[key]:
        if not (isinstance(entry, list) and len(entry) == 2
                and all(isinstance(field, int) and not isinstance(field, bool) for field in entry)):
            raise TypeError(f"{recreate_dir / CONFIG_NAME}: every `{key}` entry is "
                            f"[address, length], two integers -- not {entry!r}")
        address, length = entry
        if not 0 < length <= TRAP_SAVE_BAND_MAX:
            raise ValueError(f"{recreate_dir / CONFIG_NAME}: `{key}` entry at {address:#x} has length "
                             f"{length}; a register save band is 1..{TRAP_SAVE_BAND_MAX} bytes")
        if address <= 0:
            raise ValueError(f"{recreate_dir / CONFIG_NAME}: `{key}` entry address {address:#x} "
                             f"is not a program address")
        bands.append((address, address + length))
    return tuple(bands)


BATCH_KEYS = {
    # key: (type, required) -- the batch loop's per-project facts (batch/suite.py, batch/status_table.py, ...)
    "functions_in_program": (int, True),   # the program's function count (names.txt), STATUS.md's denominator
    "spliced_program": (str, True),        # what the splice writes, as STATUS.md names it (build/splice/GAME.PRG)
    "entry_regs": (dict, False),           # registers every case starts with, {"a4": 0x30e6e} for small-model C
    "irq_entry_sr": (int, False),          # an `irq` function's stacked status word (default 0x2300)
    "halt_flag": (str, False),             # an int the C sets when it reaches the game's hang: D0 then not compared
    "smoke": (str, False),                 # the on-target smoke script, relative to recreate/ (batch_check --smoke)
    "case_cache": (bool, False),           # keep each generator's drawn cases under build/cases/ (cases.drawn): only
                                           # for a project whose generators never call the candidate (C) library
    "target": (dict, False),               # the project verifies its C on its own target build: TARGET_KEYS
}

# [batch.target]: the C is verified as the target program (FMP: the splice on Musashi), not as the host library, so
# batch/mutate.py builds and judges each mutant that way. The build script is run as
#   python <build> --build <slot dir> [--source <src/x.c>=<mutated copy>] [--include <copy of include/>]
# and must leave its program there; the suite then runs with <dir_variable> naming that slot dir, and its test
# function's ids are the catalog names (`[name]`) when RECREATE_CASE_SHARDS=1, as batch/suite.py's are.
TARGET_KEYS = {"build": str, "suite": str, "test": str, "dir_variable": str}


def _batch(raw, recreate_dir):
    """The ``[batch]`` table, checked key by key against BATCH_KEYS; None when the project has none."""
    table = raw.get("batch")
    if table is None:
        return None
    where = f"{recreate_dir / CONFIG_NAME} [batch]"
    unknown = set(table) - set(BATCH_KEYS)
    if unknown:
        raise KeyError(f"{where}: unknown key(s) {sorted(unknown)}; known: {sorted(BATCH_KEYS)}")
    for key, (kind, required) in BATCH_KEYS.items():
        if key not in table:
            if required:
                raise KeyError(f"{where}: `{key}` is required")
            continue
        if not isinstance(table[key], kind) or (kind is not bool and isinstance(table[key], bool)):
            raise TypeError(f"{where}: `{key}` must be a {kind.__name__}, not {table[key]!r}")
    target = table.get("target")
    if target is not None and (set(target) != set(TARGET_KEYS)
                               or not all(isinstance(target[key], kind) for key, kind in TARGET_KEYS.items())):
        raise KeyError(f"{where}: `target` takes exactly {sorted(TARGET_KEYS)}, each a string; got {target!r}")
    return SimpleNamespace(entry_regs=dict(table.get("entry_regs", {})), irq_entry_sr=table.get("irq_entry_sr", 0x2300),
                           halt_flag=table.get("halt_flag"), smoke=table.get("smoke"),
                           case_cache=table.get("case_cache", False),
                           target=SimpleNamespace(**target) if target is not None else None,
                           functions_in_program=table["functions_in_program"], spliced_program=table["spliced_program"])


def load(recreate_dir):
    """Read ``<recreate_dir>/project.toml`` and bind it to the kit. Idempotent.

    Returns the config namespace: name, dir, prg, names, lib (absolute paths) plus
    load_base / image_size, the optional heap_base / heap_limit / fs_base, and the optional
    tos_malloc_unused / tos_xbios_video_unmodeled waivers (see harness's _vet_os_memory_map and
    _vet_os_event_state). Re-binding the kit to a *different* project inside one process is refused
    — the module-level constants derived here are already frozen.
    """
    global _CONFIG
    recreate_dir = Path(recreate_dir).resolve()
    if _CONFIG is not None:
        if _CONFIG.dir != recreate_dir:
            raise RuntimeError(f"recreate_kit is already bound to {_CONFIG.dir}; "
                               f"cannot rebind it to {recreate_dir} in the same process")
        return _CONFIG

    with open(recreate_dir / CONFIG_NAME, "rb") as fh:
        raw = tomllib.load(fh)
    poked_input_unused = _bool_flag(raw, "tos_poked_input_unused", recreate_dir)
    cfg = SimpleNamespace(
        name=raw["name"],
        dir=recreate_dir,
        prg=(recreate_dir / raw["prg"]).resolve(),
        names=(recreate_dir / raw["names"]).resolve(),
        lib=(recreate_dir / (os.environ.get(LIB_OVERRIDE_VARIABLE) or raw["lib"])).resolve(),
        load_base=raw["load_base"],
        image_size=raw["image_size"],
        # Optional: where the modeled Malloc arena starts, for a project whose program covers the
        # kit's default. None = that default; emu.OS_HEAP_BASE is the resolved value, installed into
        # both .so files at import and vetted by harness._vet_os_memory_map.
        heap_base=_heap_base(raw, recreate_dir),
        # Optional: the first address the arena may not reach, for a project whose free window ends
        # below the kit's own ceiling (emu.OS_FS_TABLE). None = that ceiling; emu.HEAP_LIMIT is
        # the resolved value, and emu.run() refuses any run that grew the bump pointer past it.
        heap_limit=_heap_limit(raw, recreate_dir),
        # Optional: how deep below the stack top call frames may write (emu.STACK_SCRATCH); None =
        # the kit's 0x400. For a project whose call chains nest big frames deeper than that.
        stack_scratch=_stack_scratch(raw, recreate_dir),
        # Optional: where the staged-file window starts — the table, with its staging area a fixed
        # distance above it. None = the kit's own default; emu.OS_FS_TABLE / emu.OS_FS_STAGING are
        # the resolved addresses, installed into both .so files at import and vetted by
        # harness._vet_os_memory_map. A project sets it when the default window is too small for the
        # files its boot opens.
        fs_base=_fs_base(raw, recreate_dir),
        # Optional: the game issues no GEMDOS Malloc, so the modeled heap is never allocated from
        # and may sit inside its program. The project.toml declaring it must justify it there.
        tos_malloc_unused=_bool_flag(raw, "tos_malloc_unused", recreate_dir),
        # Optional: the game reads none of the harness-poked input state (no console call, no
        # Random, no Giaccess, no Kbdvbase), so the poked block may sit inside its program — which
        # a load_base below OS_POKE_BLOCK_END forces. See harness._vet_os_memory_map. The claim is
        # then enforced from both directions rather than trusted: harness.make_image refuses any
        # poke landing in the block, and emu._vet_no_poked_input_read refuses any run in which the
        # game's own code reads it.
        tos_poked_input_unused=poked_input_unused,
        # Optional, and only meaningful under the waiver above: the spans inside that block which
        # are the PROGRAM's OWN DATA rather than the model's. See _program_data_ranges.
        poked_input_program_data=_program_data_ranges(raw, recreate_dir, poked_input_unused),
        # Optional: bytes the original's trap glue parks registers in, left out of the byte compares
        # (see _trap_save_bands). The project.toml declaring one names the glue that writes it.
        trap_save_bands=_trap_save_bands(raw, recreate_dir),
        # Optional: this game's cores model the XBIOS video and colour group (Setscreen, Setpalette,
        # Setcolor, Vsync) as their OWN no-ops rather than through the kit's `os_setscreen` /
        # `os_setpalette` / `os_setcolor` / `os_vsync` doors, so the oracle records those events and
        # the candidate cannot. The waiver drops the four kinds from BOTH streams before they are
        # compared (harness._vet_os_event_state) — which is exactly the coverage every project had
        # before the doors existed, declared instead of assumed. Dropping it is a reconstruction
        # pass, not a config change: every one of that project's call sites has to route through the
        # door before the stream can match.
        tos_xbios_video_unmodeled=_bool_flag(raw, "tos_xbios_video_unmodeled", recreate_dir),
        # Optional: turn on the seeded hardware model's opt-in MFP group (os.h, OS_HW_OPTIN_MFP) -- the
        # interrupt enables and masks, VR, Timer A's control and data -- for a game whose cores read them.
        # Off (the default) they stay unmodeled, as every other project has them. emu.HW_OPTIN is the mask,
        # installed into both .so files at import.
        hw_mfp_registers=_bool_flag(raw, "hw_mfp_registers", recreate_dir),
        # Optional, with hw_mfp_registers: the opt-in MFP group keeps a run's BYTE stores, so a read after the
        # run's own store is served it rather than refused as stale (a game that starts two samples in one run).
        hw_mfp_write_through=_bool_flag(raw, "hw_mfp_write_through", recreate_dir),
        # Optional: turn on the opt-in DMA/FDC group (os.h, OS_HW_OPTIN_FDC) -- $ff8604's word and the DMA address
        # counter -- for a game that drives the floppy controller itself (FMP's copy protection, since removed). Off, as every other
        # project has them, they stay unmodeled.
        hw_fdc_registers=_bool_flag(raw, "hw_fdc_registers", recreate_dir),
        # Optional: the batch loop's facts (BATCH_KEYS); a project that has no catalog yet leaves it out.
        batch=_batch(raw, recreate_dir),
    )

    if str(ORACLE) not in sys.path:
        sys.path.insert(0, str(ORACLE))
    import loader                                   # noqa: E402  (only importable after the path insert)
    loader.LOAD_BASE = cfg.load_base
    loader.IMAGE_SIZE = cfg.image_size

    _CONFIG = cfg
    return cfg


def current():
    """The bound config, or a loud error if no project has been bound yet."""
    if _CONFIG is None:
        raise RuntimeError("no project bound — call recreate_kit.project.load(<recreate dir>) "
                           "before importing the kit's oracle/harness modules")
    return _CONFIG
