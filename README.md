# st-recreate

From an Atari ST game binary to C source that compiles and recreates the same program, verified function by
function against the original instructions.

```
disk image ──extract──▶ GAME.PRG ──Ghidra──▶ names.txt, decomp.c, listing.asm ──batch loop──▶ src/*.c
                                                                              │
                                             spliced GAME.PRG ◀─────splice────┘─────▶ Hatari smoke
```

1. **Extract** the program from its floppy image (`tools/stx_extract.py`, `tools/st_extract.py`).
2. **Map** it with Ghidra: a headless import, then a naming loop on `names.txt` until every function has a name
   read from its body. Ghidra exports the decompiled C (to read) and the named assembly listing (to rebuild
   from).
3. **Rebuild** it in C, a few functions per batch. Each function runs as the original 68000 code under Musashi
   and as the C on the same memory image; every byte must match (`tools/recreate_kit`). A batch is one command,
   `make batch`: tests, splice test, mutation test.
4. **Splice** the verified C back into the original program and boot it in Hatari, until no original code is
   left.

[`docs/workflow.md`](docs/workflow.md) walks through each phase; [`docs/README.md`](docs/README.md) indexes the
rest.

Note that Claude was used at every step. Once the original program is disassembled and decompiled and the
"functions" identified, the conversion is done iteratively in batches of several functions until everything is
converted. In your own project you can choose to strictly stick to the original or to enhance it.

## Projects

| Project | Program | State |
|---|---|---|
| [`projects/fmp`](projects/fmp/README.md) | Full Metal Planète (1989): the game, `FULL.PRG`, and its emblem editor, `EMBLEMES.TOS` | `FULL.PRG`: all 482 functions named; 476 reconstructed and verified (the copy protection's 6 removed), 452 spliced ([STATUS](projects/fmp/recreate/STATUS.md)). `EMBLEMES.TOS`: all 198 functions named (`projects/fmp/emblemes/`) |

### Build Full Metal Planète from the C

The reconstructed C compiles into a new `FULL.PRG` with `make`, Python 3 and the cross compiler `m68k-linux-gnu-gcc`
with its binutils alone: no game file, no Ghidra, no emulator.

```bash
cd projects/fmp/recreate
make release            # -> build/release/FULL.PRG
```

To install the compiler and to play the result with the original disk's pictures and sounds:
[`projects/fmp/recreate/README.md`, "Build the game"](projects/fmp/recreate/README.md#build-the-game).

## Layout

| Path | What |
|---|---|
| `tools/recreate_kit/` | the differential harness: PRG loader, Musashi oracle, TOS and hardware model, the batch loop (`batch/`) |
| `tools/ghidra_scripts/`, `tools/*.sh` | the Ghidra pipeline: import (`headless.sh`), `reapply.sh`, exports, name dumps |
| `tools/new_project.sh`, `tools/project_template/` | scaffold a new game: Ghidra wrappers and a `recreate/` bound to the kit |
| `tools/prg.py`, `prg_relayout.py` | the PRG library (header, relocations, 68000 decoder) and the PRG writer |
| `tools/st*_extract.py`, `st_build.py`, `st_pixels.py`, `hatari_headless.py`, `split_decomp.py`, `port_names.py` | disk images, pixels, Hatari runs, the per-module split, carrying names between binaries |
| `projects/<game>/` | `names.txt`, `modules.txt`, Ghidra wrappers, `recreate/` (the C, its catalog, generators, STATUS) |
| `docs/` | the workflow, and Atari ST reference |

## Setup

- Ghidra 12 with a JDK (`tools/ghidra_env.sh` finds them beside the repository or through `GHIDRA_HOME`).
- Python 3.11+, `clang` or `cc`, `make`; per project `cd projects/<game>/recreate && make venv`.
- `git` and network access on the first test build: the kit clones the Musashi 68000 core from its GitHub repository
  into `tools/recreate_kit/oracle/musashi/` (gitignored).
- For the image tools (`tools/st_pixels.py`'s PNGs, Hatari screenshots, FMP's `.PAK` viewer): Pillow
  (`pip install pillow`).
- For the splice: `m68k-linux-gnu-gcc`. For the smoke run: Hatari (EmuTOS is enough).
- Binaries and disk images are not in the repository: put a game's files in `projects/<game>/bin/`.
- Building FMP's `FULL.PRG` from the C needs only the cross compiler of this list: "Build Full Metal Planète from the
  C" above.

The docs and the kit's comments name earlier games (Buggy Boy, Joust, Wonder Boy, Bubble Ghost, Zynaps, BLACK ICE,
Flying Shark) where a rule was first measured; that earlier work is not part of this repository, and nothing here
needs it. Full Metal Planète (`projects/fmp`) is the worked example.

## License

ISC (see `LICENSE`). The games themselves, their binaries and disk images are not covered and not included.
