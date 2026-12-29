# st-recreate

From an Atari ST game binary to C source that compiles and recreates the same program, verified function by
function against the original instructions.

## Purpose

I got my Atari 520 STE around 1990, when I was a teenager. I really enjoyed the games and I was fascinated by some of them.
The quality of what the developers of that era were able to produce deserves to be remembered and we must preserve this heritage.

Keeping the original versions is fundamental but being able to read the code is, from my point of view, as important.
Obviously these games were not necessarily written in C, but this language makes it possible to reconstruct the algorithms and understand what was written at that time.

## Architecture

```
disk image ──extract──> GAME.PRG ──Ghidra──> names.txt, decomp.c, listing.asm ──batch loop──> src/*.c
                                                                              │
                                             spliced GAME.PRG <─────splice────┘─────> Hatari smoke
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

Claude was used at every step. Once the original program is decompiled and the "functions" identified, the conversion is done iteratively in batches of several functions until everything is converted. In your own project you can choose to strictly stick to the original or to enhance it.

## Projects

| Project | Program | State |
|---|---|---|
| [`projects/fmp`](projects/fmp/README.md) | Full Metal Planète (1989): the game, `FULL.PRG`, and its emblem editor, `EMBLEMES.TOS` | `FULL.PRG`: all 482 functions named; 476 reconstructed and verified (the copy protection's 6 removed), 452 spliced ([STATUS](projects/fmp/recreate/STATUS.md)). `EMBLEMES.TOS`: all 198 functions named (`projects/fmp/emblemes/`) |

### Build Full Metal Planète from the C

Avec cette reconstruction en C je voulais rendre hommage aux développeurs de ce jeu qui a occupé de nombreuses après-midi de ma jeune adolescence. Encore merci !

With this reconstruction in C I wanted to pay tribute to the developers of this game, which filled many afternoons of my early teens. Thank you again!

That game was one of my favourites. I always wanted to understand how the computer player was able to play and this quest finally has its answer.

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

- Ghidra 12 and the JDK it asks for (Java 25 for Ghidra 12.2), for the analysis only: see "Installing Ghidra" below.
- Python 3.11+, `clang` or `cc`, `make`; per project `cd projects/<game>/recreate && make venv`.
- `git` and network access on the first test build: the kit clones the Musashi 68000 core from its GitHub repository
  into `tools/recreate_kit/oracle/musashi/` (gitignored).
- For the image tools (`tools/st_pixels.py`'s PNGs, Hatari screenshots, FMP's `.PAK` viewer): Pillow
  (`pip install pillow`).
- For the splice: `m68k-linux-gnu-gcc`. For the smoke run: Hatari (EmuTOS is enough).
- Binaries and disk images are not in the repository: put a game's files in `projects/<game>/bin/`.
- Building FMP's `FULL.PRG` from the C needs only the cross compiler of this list: "Build Full Metal Planète from the
  C" above.

### Installing Ghidra

Needed for the analysis (`run.sh`, `reapply.sh`, the naming loop), not to build a game from its C.

1. **A JDK**, the version Ghidra asks for: Java 25 or later for Ghidra 12.2 (`application.java.min` in its
   `Ghidra/application.properties`). The full JDK, not only the runtime.
   - Fedora: `sudo dnf install java-25-openjdk-devel`
   - Debian / Ubuntu: `sudo apt install openjdk-25-jdk` (where the release carries it)
   - macOS: `brew install openjdk` (or `brew install ghidra`, which brings its own)
2. **Ghidra**: download the release zip (`ghidra_<version>_PUBLIC_<date>.zip`) from
   <https://github.com/NationalSecurityAgency/ghidra/releases>.
3. **Unzip it beside the repository**, in the folder that holds `st-recreate/`:
   ```bash
   cd ..                                   # the folder that holds st-recreate/
   unzip ghidra_12.2_PUBLIC_<date>.zip     # -> ghidra_12.2_PUBLIC/, next to st-recreate/
   ```
4. **Environment variables, only if needed.** `tools/ghidra_env.sh` finds Ghidra beside the repository (the newest
   `ghidra_*_PUBLIC`) or in Homebrew's Cellar, and the newest JDK recent enough under `/usr/lib/jvm`
   (`java-<N>-openjdk`, `java-<N>-openjdk-<arch>`, `jdk-<N>`) or Homebrew's. Otherwise:
   - `GHIDRA_HOME`: the folder holding `support/analyzeHeadless`, e.g. `/opt/ghidra_12.2_PUBLIC`
   - `JAVA_HOME`: the JDK's folder, e.g. `/usr/lib/jvm/java-25-openjdk-amd64`
5. **Check it**, from the repository's root:
   ```bash
   bash -c 'source tools/ghidra_env.sh && echo "$GHIDRA" && "$JAVA_HOME/bin/java" -version'
   ```
   It prints Ghidra's folder and the Java version, or says what is missing. The GUI is `ghidraRun` in Ghidra's
   folder (`docs/ghidra-gui.md`).

This kit was initially based on the [atari_reverse](https://github.com/geogeo28/atari_reverse) project.

## License

ISC (see `LICENSE`). The games themselves, their binaries and disk images are not covered and not included.
