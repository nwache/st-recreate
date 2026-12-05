# Full Metal Planète — C reconstruction

The goal: readable C that rebuilds the same game, compiled for a 520 ST/STE (68000, 512 KB).
Names come from `../names.txt`; each function's comment gives the original address it rebuilds.

## How a function is verified

The shared differential harness (`tools/recreate_kit`, documented in its README) loads `../bin/FULL.PRG` into a flat 1 MB image at `0x10000`
(so image addresses are Ghidra addresses), runs the ORIGINAL routine under the Musashi 68000 core and
the reconstruction's C on a copy of the same image, and diffs the two: every byte of memory, the
returned registers, and the off-image OS/hardware event streams. A function is verified when its
catalog cases are green under `make test`.

```bash
cd projects/fmp/recreate
make venv        # once: .venv with pytest (requirements.txt)
make test        # builds build/libfmp.so + the shared oracle, runs the differential suite and the host tests
```

The first `make test` (or `make oracle`) builds the shared `liboracle.so` from Musashi in
`tools/recreate_kit/oracle/musashi/` (gitignored, upstream `313ebf1`, 2026-03-08).

### Adding a function

1. Write the C in `src/<module>.c` (prototype in `include/`), addresses through `FMP_ADDR`.
2. Add a `Function(...)` line to `catalog.py`: entry, the original's stack layout (`w`/`l`/`rest`),
   result width, source file.
3. Add a generator (a batch's go in `test/gen_batchNN.py`) with `@case("name")` from
   `recreate_kit.batch.cases`, usually starting from `world.world(rng, shift)`. The catalog suite
   (`test/test_catalog.py`, the kit's `batch/suite.py`) then runs the C against the original on its cases.
4. `make splice` puts it in the spliced FULL.PRG. It refuses a function whose callers read registers
   GCC code does not keep (`atari/splice/callsites.py`); mark such a one `splice=False`.
5. `make batch ARGS="src/<module>.c:name,other"` runs the batch's checks in one go: the STATUS.md table
   (`make status`), `make test`, `make splice`, and a mutation test of those functions' bodies
   (`make mutate`); add `--smoke` for the Hatari run.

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

## Build-time switches

| Switch | Default | Effect when 1 |
|---|---|---|
| `FMP_SKIP_COPY_PROTECTION` | 0 — the original floppy check runs | the spliced program's check (`src/protection.c`) passes without touching the drive, so it runs from a plain copy |

Set one for the spliced program with `python3 atari/splice/splice.py --define FMP_SKIP_COPY_PROTECTION=1`;
`make test` builds the older target-only port's switch test (`atari/protection_target.c`) both ways.

## On target (Hatari)

**The spliced FULL.PRG** ([`atari/splice/`](atari/splice/README.md), `make splice`) is the ST build
today: the original program with every verified function replaced by its C, cross-compiled with
`m68k-linux-gnu-gcc -mcpu=68000`, and a drop-in for the original file. It is checked twice: against the
original on the Musashi core (`atari/splice/test_splice.py`), and in Hatari (`atari/splice/smoke.py`),
where it boots from `AUTO\`, passes the copy protection from the original `.stx`, and plays computer
turns through the C. Every function the program can reach runs as C: `atari/splice/reach.py` proves that no
original function runs (two original instructions outside any function still do: `atari/splice/README.md`), and
fails the build otherwise (so a new function marked
`splice=False` must be one nothing reaches). The C carries the few registers the original's callees read
uncleared in shadows (`include/regs.h`). `STATUS.md` keeps the count (generated from `catalog.py`).

**The standalone FULL.PRG** ([`atari/standalone/`](atari/standalone/README.md), `make standalone`) is the
same program built without the original: the same compiled C and stubs, linked with the program's data
(`atari/standalone/data.S`, not committed: it holds the original's bytes, so `extract_data.py` writes it from
`bin/` once) and nothing of the original's code (its place is filled with ILLEGAL). Building it then needs only the
cross toolchain. It is checked against the splice byte for byte, against the
original on Musashi by the same `test_splice.py`, and in Hatari by the same smoke (`--side standalone`).

The original disk image is read from beside the repository: `Full Metal Planète - Infogrames.stx` in the
folder that holds `st-recreate/` (`../tools/protection_probe.py`, `IMAGES`). `../tools/protection_probe.py` boots the original disk images and records the copy-protection verdict.
Under EmuTOS a 512 KB machine runs out of memory in `game_main` before the check (the original program
too), so every Hatari run here uses 1 MB; testing the 520 ST target itself will need an original TOS ROM.
