# Full Metal Planète — C reconstruction

The goal: readable C that rebuilds the same game, compiled for a 520 ST/STE (68000, 512 KB).
Names come from `../names.txt`; each function's comment gives the original address it rebuilds.

## How a function is verified

The shared differential harness (`tools/recreate_kit`, documented in its README) loads `../bin/FULL.PRG` into a flat 1 MB image at `0x10000`
(so image addresses are Ghidra addresses), runs the ORIGINAL routine under the Musashi 68000 core and
the reconstruction's C on a copy of the same image, and diffs the two: every byte of memory, the
returned registers, and the off-image OS/hardware event streams. That is the HOST differential, `make host`.

`make test` verifies the C as the ST runs it: the spliced program (the C cross-compiled for the 68000 and linked into
the original, [`atari/splice/`](atari/splice/README.md)) against the original, both on Musashi, every catalog
function's cases. A function is verified when they are green there. The native rewrite (STATUS.md) needs it: plain C
data cannot share the original's image on a 64-bit little-endian host, so the host differential goes once the first
module turns native.

```bash
cd projects/fmp/recreate
make venv        # once: .venv with pytest (requirements.txt)
make test        # = make splice: build/splice/FULL.PRG, then every function's cases on it and on the original
make host        # the host differential (build/libfmp.so against the shared oracle), until the native rewrite
make progress    # from another terminal: what a running make test is doing (each item's cases, an estimate)
make calibrate   # a fresh checkout, before its first make test: three cases per function measure what each costs, so
                 # the full run splits the slow functions into ~90 s items across every core
```

Each function's generated cases are kept in `build/cases/` (the kit's case cache, `project.toml` `case_cache`),
keyed by a fingerprint of the generators, the program and the oracle: an edit to any of them draws afresh, and
deleting the folder forces it.

The first `make test` (or `make oracle`) builds the shared `liboracle.so` from Musashi in
`tools/recreate_kit/oracle/musashi/` (gitignored, upstream `313ebf1`, 2026-03-08).

### Adding a function

1. Write the C in `src/<module>.c` (prototype in `include/`), addresses through `FMP_ADDR`.
2. Add a `Function(...)` line to `catalog.py`: entry, the original's stack layout (`w`/`l`/`rest`),
   result width, source file.
3. Add a generator (a batch's go in `test/gen_batchNN.py`) with `@case("name")` from
   `recreate_kit.batch.cases`, usually starting from `world.world(rng, shift)`. The catalog suite
   (`atari/splice/test_splice.py` under `make test`; the kit's `batch/suite.py` under `make host`) then runs the C
   against the original on its cases.
4. `make splice` puts it in the spliced FULL.PRG. It refuses a function whose callers read registers
   GCC code does not keep (`atari/splice/callsites.py`); mark such a one `splice=False`: it keeps a stub nothing
   jumps to, and `make test` enters its C through that.
5. `make batch ARGS="src/<module>.c:name,other"` runs the batch's checks in one go: the STATUS.md table
   (`make status`), `make test`, and a mutation test of those functions' bodies (`make mutate`: each mutant
   built as a splice and judged by `test_splice.py`, project.toml `[batch.target]`); add `--smoke` for the Hatari run.

### Writing a core for the harness

- A core takes `uint8_t *image` and reaches every original address through `machine.h`
  (`be16`/`be32`/`wr16`/`wr32`). On the ST the image base is 0, so the same code runs on real memory.
- Addresses and struct offsets are named in `include/` (`fmp.h`, `addrs.h`) — no bare hex — and every
  address inside the program goes through `FMP_ADDR` (the spliced ST build relocates them).
- An address is a 32-bit number: sum it before it meets the pointer, `image + (base + offset)`. With
  `image + base + (uint32_t)(signed)` a negative offset lands 4 GB past the image on a 64-bit host
  (the catalog suite's `test_no_signed_offset_added_to_the_pointer_separately` refuses the form).
- An array the original keeps in its frame and passes down by address (`pea -418(a5)`) is a
  `FRAME_ARRAY` (`include/frame.h`): a real stack array on the ST, and on the host a slice of the image's
  own stack band (given back when the block ends), which the differential leaves out as it does the
  original's frame. What the callees make of it is compared; the array's bytes are not.
- The original's small-model data base is `a4 = 0x30e6e` (`FMP_A4`); `project.toml`'s `[batch]
  entry_regs` starts every catalog case with it.
- C stack arguments for the oracle go at `emu.STACK_TOP + 4` onwards (the return address is at
  `STACK_TOP`); a routine's slice runs from any address to `stop_pc`.
- `project.toml` moves the Malloc arena to `0x58000`: TEXT+DATA end at `0x2a8d4`, the globals the
  header's 4-byte BSS leaves out reach about `0x2bb50`, and the spliced program, loaded `0x4000` higher
  by the splice test, grows past the old `0x40000` and `0x4c000`.

## Layout

| Path | What |
|---|---|
| `src/`, `include/` | cores, compiled into the candidate `build/libfmp.so` the harness drives |
| `atari/` | TARGET-ONLY code (hardware, Supexec); the ST build's, never in the candidate |
| `atari/standalone/` | the standalone FULL.PRG, from the C and the program's data alone: build (`standalone.py`), the data (`data.S`, not committed: written by `extract_data.py` from `bin/`), checks against the splice (`test_standalone.py`) |
| `atari/splice/` | the spliced FULL.PRG: build (`splice.py`), the inherited-register analysis (`inherited.py`), the proof no original code runs (`reach.py`), Musashi check (`test_splice.py`), Hatari smoke (`smoke.py`) |
| `test/test_*.py` | differential batteries; `test/test_*_switch.c` are host tests of `atari/` |
| `catalog.py` | every reconstructed function: entry, the original's stack layout, result width, source (rows: the kit's `batch/schema.py`). `splice.py`, the catalog suite and `atari/splice/test_splice.py` all read it |
| `test/gen_*.py`, `test/world.py` | a case generator per catalog function (`@case`), and a random but consistent game state to build cases from |
| `project.toml`, `test/conftest.py`, `test/harness.py` | the binding to the kit (`[batch]`: the catalog suite's facts) |
| `STATUS.md` | per-function state: what is reconstructed and what has verified it |

## No copy protection

The original's game_main Supexec's a floppy check and, on a copy of the disk, clears the computer players'
buffers. The reconstruction leaves it out (removed 2026-12-06), so the programs built from the C run from any
disk. The original the tests run as the oracle skips the same slice ([`oracle_patches.py`](oracle_patches.py),
applied by `test/harness.py` and `atari/splice/test_splice.py`), so game_main is still verified against it.

## On target (Hatari)

**The spliced FULL.PRG** ([`atari/splice/`](atari/splice/README.md), `make splice`) is the ST build
today: the original program with every verified function replaced by its C, cross-compiled with
`m68k-linux-gnu-gcc -mcpu=68000`, and a drop-in for the original file. It is checked twice: against the
original on the Musashi core (`atari/splice/test_splice.py`), and in Hatari (`atari/splice/smoke.py`),
where it boots from `AUTO\` with no floppy in the drive, loads a game and plays computer turns
through the C. Every function the program can reach runs as C: `atari/splice/reach.py` proves that no
original function runs (one original instruction outside any function still does: `atari/splice/README.md`), and
fails the build otherwise (so a new function marked
`splice=False` must be one nothing reaches). The C carries the few registers the original's callees read
uncleared in shadows (`include/regs.h`). `STATUS.md` keeps the count (generated from `catalog.py`).

**The standalone FULL.PRG** ([`atari/standalone/`](atari/standalone/README.md), `make standalone`) is the
same program built without the original: the same compiled C and stubs, linked with the program's data
(`atari/standalone/data.S`, not committed: it holds the original's bytes, so `extract_data.py` writes it from
`bin/` once) and nothing of the original's code (its place is filled with ILLEGAL). Building it then needs only the
cross toolchain. It is checked against the splice byte for byte, against the
original on Musashi by the same `test_splice.py`, and in Hatari by the same smoke (`--side standalone`).

The smoke's run of the original (`--side original`, part of the default `both`) still needs the original
disk for the original's own check: the `.stx` in the folder that holds `st-recreate/`. Under EmuTOS a 512 KB
machine runs out of memory in `game_main` before the game starts (the original program too), so every Hatari
run here uses 1 MB; testing the 520 ST target itself will need an original TOS ROM.
