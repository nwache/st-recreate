# The workflow: from a game binary to C that rebuilds it

Four phases, each with one tool chain. Full Metal Planète (`projects/fmp`) went through all of them and is the
worked example for every step below.

```
disk image ──extract──▶ GAME.PRG ──Ghidra──▶ names.txt, decomp.c, listing.asm ──batch loop──▶ src/*.c
                                                                              │
                                           spliced GAME.PRG ◀──splice─────────┘──▶ Hatari smoke
```

## 1. Extract the program

`tools/stx_extract.py` (Pasti `.stx`) and `tools/st_extract.py` (plain `.st`) list and pull files off a
floppy image. Keep the original disk image: a copy-protected game is only verifiable from the image that keeps
its protection track (FMP's `.stx`; a plain `.st` cannot hold track 79), at least until the reconstruction drops
the check (FMP's did: `projects/fmp/recreate/oracle_patches.py` skips it in the oracle too). Put the program and its data files in
`projects/<game>/bin/` (gitignored: the binaries are not ours to publish).

Check the program is a plain GEMDOS executable first (`binary-formats.md`). A packed or encrypted one has
to be unpacked before anything else (statically, or from a memory dump of the running program); this repository holds
no unpacker (`binary-formats.md`, "Expect packed files").

## 2. Map it with Ghidra: name every function

```bash
bash tools/new_project.sh <game> path/to/GAME.PRG [base] [processor]   # projects/<game>/ + recreate/ skeleton
bash projects/<game>/run.sh          # import + analysis -> decomp.c and listing.asm (wipes names: once only)
# read, then add fn/var/cmt lines to names.txt
bash projects/<game>/reapply.sh      # ~25 s: apply names.txt, re-export decomp.c, listing.asm, decomp/*.c
```

- **`names.txt` is the source of truth.** Its format is in `CLAUDE.md`; `ghidra-pipeline.md` has the
  scripts, the small-model C setup (pin a4 with `SetRegisterValue.java` so `n(a4)` globals become addresses)
  and the Ghidra gotchas; `methodology.md` how to choose names (anchors outward, verify before naming).
- **`decomp.c`** is the map: a fast read of what a function does, for naming. **`listing.asm`** is the
  ground truth the reconstruction is written from: every instruction, calls and branches named, `n(a4)`
  globals named in a trailing comment. Ghidra's C is often wrong on exactly what a byte-exact rebuild needs
  (byte vs word operations, register arguments, a register a function leaves set for its caller).
- A `modules.txt` beside `names.txt` splits the export into per-module `decomp/*.c` (FMP: 39 modules); the
  reconstruction's `src/` files follow the same modules.
- `tools/dump_locals.sh` commits signatures and locals into names.txt's generated block; `tools/port_names.py`
  carries names to a second binary sharing code (FMP's `EMBLEMES.TOS`).

The naming pass is done when every function has a name read from its body (`# ctx` marks one inferred from
context). Set `functions_in_program` in `recreate/project.toml` then.

## 3. Rebuild it: the batch loop

The reconstruction lives in `projects/<game>/recreate/`. Each function is rewritten in C over a flat 1 MB image
(`uint8_t *image`, every original address reached through `machine.h`'s `be16`/`be32`/`wr16`/`wr32`), and
verified by running the original's instructions under Musashi and the C on the same image, then comparing every
byte of memory, the returned registers and the OS/hardware event streams (`tools/recreate_kit/README.md`).

Work goes in batches of a few functions whose callees are already verified. Per batch:

1. **Pick** the functions: callees reconstructed, and nothing the harness cannot model yet (an unmodeled trap,
   an interrupt the case cannot drive). STATUS.md's sections say what is blocked and why.
2. **Read** each function in `listing.asm` (and `decomp.c` for orientation).
3. **Write the C** in `src/<module>.c`, prototypes in `include/`. Every program address through the project's
   address macro (FMP: `FMP_ADDR`, so the splice can relocate it), every offset and constant named, semantic
   names for what the asm keeps in registers, a comment giving the original address.
4. **Add the catalog row** in `catalog.py` (entry, the original's stack layout, result width, source, splice).
5. **Write the generator**, `test/gen_batchNN.py`: cases that reach every branch from the game's own data
   (`generators.md`).
6. **`make batch ARGS="src/<module>.c:fn_a,fn_b"`**: STATUS table, `make test`, `make splice`, and a mutation
   test of those bodies (a project whose `make test` is its target build -- FMP since the native rewrite
   began -- runs the splice once, as `make test`, and builds and judges its mutants as splices too: section 4).
   A mutant that survives is a branch no case reaches: seed data that reaches it, or record it in STATUS.md as
   unpinned with the reason. Add `--smoke` every fifth batch.
7. **Review**: one reviewer agent reads the C against the asm (argument orders, signedness, byte/word/long
   sizes, loop exits), since the tests only show what the cases exercise.
8. **Document**: a STATUS.md section (what the batch reconstructed, how its cases reach it, the review, the
   mutation survivors), and the names.txt lines for any global or rename the batch found.
9. **Commit** the batch (`CLAUDE.md`, "Commits").

`gotchas.md` lists what has gone wrong in this loop before.

## 4. Run it on target: the splice and the smoke run

**The splice is per project, not part of the kit.** FMP's is `projects/fmp/recreate/atari/splice/` (`splice.py`, its
`test_splice.py`, the Hatari `smoke.py`), written for its program (FULL.PRG's address macros, its stubs, its symbols);
`tools/new_project.sh` does not create one. A new project writes its own, FMP's as the model, and adds `splice` and
`smoke` to its Makefile and project.toml. Until it does, `make batch` runs no splice step (it checks for the target)
and `--smoke` refuses.

`make splice` builds `build/splice/GAME.PRG`: the original program with every verified function replaced by its
C, cross-compiled with `m68k-linux-gnu-gcc -mcpu=68000`, and checks it against the original on Musashi, case by
case. A function whose callers read registers GCC code does not keep stays out (`splice=False`).

A project can make that its `make test` (kit README, "The target"): `TARGET_TEST := splice` in its Makefile and a
`[batch.target]` table in project.toml. Every catalog function is then verified on the target, the unspliced ones
through stubs nothing in the program jumps to, the mutants are built as splices, and the host differential stays as
`make host` until the project retires it (FMP did at batch 128, when its native C began reading pinned globals). FMP
made the switch when its C began turning native (plain C data, which the host library cannot share with the
original's image).

**A second program that shares the library** (FMP's `EMBLEMES.TOS`, the emblem editor) is verified the same way,
spliced into itself: the kit binds one program per process, so it gets its own `project.toml`, catalog and
generators (FMP: `recreate/emblemes/`), and the splice tools take a per-program profile (`atari/splice/target.py`,
`FMP_SPLICE_TARGET`). Its C calls the first program's library C, linked along; the library's pinned data and the
addresses it names move to the second program's through an address map built from the two `names.txt` files (the
same name), with a table inside a routine both share placed at the same offset and byte-checked where it lands. A
definition the map cannot place is discarded, so the link refuses the C that reaches it. First prove the routines
really are shared (FMP's `tools/compare_routines.py`: equal bytes, addresses aside).

The smoke run (`atari/splice/smoke.py`, `make batch ARGS="... --smoke"`) boots the spliced program in Hatari
from the original disk image and plays until the functions it watches have run. It catches what neither the
host nor Musashi can: an odd-address long access faults on a real 68000 (FMP batch 95 found one that way).

A program built from C alone, with no original code left, is the end point; `on-target-execution.md` covers the
on-target build, its seams and the bug classes the differential cannot see.
