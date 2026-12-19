# Ghidra Pipeline

Ghidra does the heavy lifting: with relocations applied it discovers functions and its
68000 decompiler emits readable C. The scripts in `tools/ghidra_scripts/` (all **Java** —
Ghidra 12 dropped bundled Jython) automate load, annotate, export, and naming. For
interactive exploration in the GUI, see [`ghidra-gui.md`](ghidra-gui.md).

## Install / launch (macOS, Homebrew)

- GUI: `ghidraRun`. Headless: `.../libexec/support/analyzeHeadless`.
- Homebrew ships `openjdk@21` keg-only; the shell scripts set `JAVA_HOME` to it. If your
  sandbox blocks a Bash call that sets env vars, run the `.sh` yourself with `!`.

## The scripts

| Script | Role |
|--------|------|
| `PrgLoader.java` | Rebuild memory: create TEXT at base (arg 2, default `0x10000`), apply **all** relocations in place (the DRI `1` byte is a 254-byte SPAN, not a fixup — getting that wrong corrupts one longword every 254 bytes, see [`binary-formats.md`](binary-formats.md)), import DRI symbols as labels, set entry, disassemble. Args: `<prg-path> [base_hex]`. GUI: prompts for the file. |
| `LineAResolve.java` | Resolve Line-A (`$aXXX`) opcodes so disassembly does not stop at them: define the word as data with a naming comment, fall-through-override past it, resume disassembly, re-body the host function. Arg `reanalyze` re-runs analysis over its changes. See "Line-A opcodes" below. |
| `SeedFunctions.java` | Create a function at the start of every run of disassembled code that belongs to none — branch-only entry points and jump-table arms Ghidra reached but never attributed, which `ExportDecompC` would otherwise skip. Never seeds from a linear sweep. |
| `AtariOsTrapAnnotate.java` | Comment every `trap` with its call name (GEMDOS/BIOS/XBIOS from the pushed selector; GEM AES/VDI from `d0`), and rename thin single-trap wrappers. |
| `ExportDecompC.java` | Decompile every function to a text file (arg 1), with a function index. This is your reading material. |
| `SetRegisterValue.java` | Pin a register to a constant over every memory block, so the decompiler resolves register-relative operands to absolute addresses. Args: `<register> <hex value>`, e.g. `a4 0x24f1a`. Must run **before** auto-analysis — see "Small-model C" below. |
| `ApplyNames.java` | Apply a `names.txt` map (`fn`/`var`/`cmt`) back into the DB; disassembles+creates functions for jump-only handler stubs. Strips a trailing `# ctx` confidence tag on `fn`/`var` lines. |
| `DumpNames.java` | The reverse: export the DB's current non-default function names, data labels, and plate comments **back** to `names.txt` format — use it to recover names made/edited in the GUI. |
| `HwPortabilityScan.java` | Dump function bodies, the call graph, and every hardware/off-image memory access (with direction, size, and whether the read steers a branch) to a TSV. Args: `<out.tsv> [image_size_hex]`. Drive it with `tools/hw_scan.sh`; classify with `tools/hw_portability.py` — see [`on-target-execution.md`](on-target-execution.md), "Measure the blindness". |

> ### If your DB predates the `PrgLoader` relocation fix, RE-BOOTSTRAP IT
>
> `PrgLoader` used to treat the DRI relocation table's `1` byte as a fixup instead of a 254-byte
> span, corrupting one longword every 254 bytes of every program it loaded. Measured spurious
> fixups: **BuggyBoy 93, Joust 44, Wonder Boy 536** (against 3 real ones). `reapply.sh` does *not*
> re-import, so a DB built before the fix stays corrupt however many times you re-apply names, and
> the corruption is silent — it deletes hardware operands, invents others, and shifts immediates.
> Reconstructions are unaffected (the differential oracle always used `prg.parse_reloc`, which
> was correct), but every `decomp.c`, every disassembly read out of the GUI, and any name derived
> from a corrupted operand are suspect. `ghidra_proj/` and `decomp.c` are gitignored, so the fix
> costs only time: `bash projects/<name>/run.sh` then `bash projects/<name>/reapply.sh`.

## Bootstrap (once per game)

```bash
bash projects/<name>/run.sh          # wraps tools/headless.sh
```
This raw-imports the PRG (`68000:BE:32:default`, BinaryLoader base 0), runs `PrgLoader`
**as a pre-script** (before analysis, so analysis sees the correct memory), then
`LineAResolve`, auto-analysis, `LineAResolve reanalyze` + `SeedFunctions`, then trap
annotation, then `ExportDecompC` → `decomp.c`. The Ghidra project is left in
`projects/<name>/ghidra_proj/` — openable in the GUI.

`LineAResolve` runs twice on purpose: before analysis it unblocks the entry path, and
after analysis it catches Line-A words in code only auto-analysis reached.

Why raw import + pre-script (not a custom Ghidra Loader)? A real Loader needs a Gradle
build against your Ghidra install; the pre-script approach is zero-build and equivalent.

**Processor** defaults to `68000:BE:32:default`. For programs that use 68010/020/030
instructions (`movec`, `moves`, extended addressing), pass `68000:BE:32:MC68030` as the
6th arg to `headless.sh` (or `new_project.sh <name> <prg> <base> 68000:BE:32:MC68030`) so
the decompiler decodes them instead of flagging "unable to resolve constructor". Base
68000 is right for the vast majority of ST games.

**Extra pre-scripts.** Everything after the 6th argument of `headless.sh` is one more
pre-script invocation, each passed as a single word-split string and inserted after
`PrgLoader` and before `LineAResolve` — i.e. still ahead of auto-analysis:

```bash
bash tools/headless.sh "$PROJ" name "$PRG" 0x10000 decomp.c 68000:BE:32:default \
  "SetRegisterValue.java a4 0x24f1a" \
  "ApplyNames.java out/seed_functions.txt"
```
A project that needs none passes none, so every existing `run.sh` is unaffected. Use it for
anything analysis itself must see: a tracked register value (below), or an `fn` seed for a
function only reached indirectly (Bubble Ghost's global-data initialiser is called through
`jsr 48(a5)`, so flow analysis never disassembles the 1 KB behind it).

## Small-model C: when every global is `n(a4)`

**Symptom.** The decompile is full of `*(short *)(a4 + -8560)` — or of `unaff_A4` where
Ghidra gave up on the register entirely — and **no global has an address**, so there is
nothing for a `var 0x<addr> <name>` line to attach a name to. The linear listing shows
`n(a4)` (or `n(a5)`) on nearly every data access, and the entry code copies a segment
around before calling `main`.

**Mechanism.** Alcyon/DRI C in the small model (and Megamax-style compilers) reaches all
static data off one base register. TOS loads the file as `[TEXT][DATA][BSS]`, but the crt0
immediately moves DATA *above* BSS, zeroes BSS, and parks `a4` on the new BSS/DATA
boundary — so at run time the layout is `[TEXT][BSS][DATA]`, negative offsets are
variables and positive ones initialised data. A Ghidra image built from the **file** layout
therefore has every global at the wrong address, and the base register is a mystery value.

**The fix, two steps, both before analysis.**

```bash
python3 tools/prg_relayout.py bin/GAME.PRG -o bin/GAME_RT.PRG   # rebuild in the run-time layout
```
`prg_relayout.py` maps every image offset through `runtime_offset` (TEXT unchanged, DATA up
by `blen`, BSS down by `dlen`), moving the bytes, each relocation's position, and each
relocation's target value; the output header folds BSS into text so an ordinary loader —
`PrgLoader.java` included — lays the whole run-time image down as one initialised block. Feed
Ghidra *that* image, then pin the base register with the extra pre-script above:
`SetRegisterValue.java a4 <boundary>`, where the boundary is `load base + text length of the
rebuilt image` (read it back from the header, don't retype it as a literal). The decompiler
reads the ProgramContext's register values at each function entry, so a value set after
analysis is too late.

**The address rule that results.** *Ghidra address == run-time address*, for TEXT, BSS and
DATA alike, and `n(a4)` decompiles as `DAT_<boundary + n>` — signed, so negative is BSS and
positive is DATA. No conversion in either direction, and `var` lines land on real globals. On
Bubble Ghost this turned 10,031 `a4 + n` expressions into **zero**, and 8,166 globals into
addressed `DAT_*` labels; see [`atari_reverse:projects/bubbleghost/README.md`](atari_reverse:projects/bubbleghost/README.md).

**What the rest of such a program looks like — the stack-args ABI, the two trap trampolines that file
the caller's A1/A2, and the compiler's straight-line initialiser — is
the atari_reverse workspace's `docs/agent-playbook.md`, "When the target is COMPILED C, not hand asm".** Read it
before porting one; the relayout above is only the first of its five facts.

## The naming loop (the actual work)

```
read decomp.c → decide names → append fn/var/cmt lines to names.txt → reapply.sh → re-read
```
```bash
bash projects/<name>/reapply.sh      # apply names.txt + re-export decomp.c (no re-analysis)
```
Names are `SourceType.USER_DEFINED` (sticky — a later re-analyze won't clobber them).
`names.txt` is the durable source of truth; the Ghidra DB is regenerable from bin + names.

`names.txt` directives (Ghidra addresses = image offset + base):
```
fn  0x10100 main
var 0x18bfc mem_base
cmt 0x10100 Game driver: never returns.
fn  0x15872 draw_crash_fx   # ctx   (named from call-context, not a body read; refinable)
```
A trailing `# ctx` tags a low-confidence, context-inferred name — `ApplyNames` ignores it.

Inside a function body:
```
local 0x1165a sVar2 choice                     # rename a decompiler variable (local_2c, iVar1, param_2)
pre   0x1170e choice is a button index 0-5     # comment printed above the statement at that address
```
`local` matches the names of ONE decompile of the function, and committing a register temp
(`iVar1`) can renumber the others on the next export: add all of a function's `local` lines from the
same `decomp.c`, reapply, re-read before adding more. A line whose new name is already present is
skipped, because after the rename ANOTHER temp often inherits the old name (`uVar1`), and renaming it
again would clash; a name never seen is reported (`local: <fn> has no variable <name>`), and so is a
clash, without aborting the script.

**`local` lines do not rebuild on a fresh import.** The decompiler splits and merges a function's
variables around what the database already holds, so a fresh import, which holds nothing, shows other
temps under other numbers. Full Metal Planète measured it: 1595 `local` lines left 232 generic names
on a fresh import, against 64 in the database that had been named. The durable form is the
database's own committed variables, which `tools/dump_locals.sh` (`DumpLocals.java`) writes into a
marked block at the end of `names.txt`:
```
sig  0x2899a custom unknown <UNASSIGNED> /void            # committed signature: storage mode, convention, return
arg  0x2899a 0 Stack[0x4]:2 top /undefined2               # parameter: ordinal, storage, name, type
lvar 0x105e2 register:00000004:4@60 tide_index /undefined4  # local: storage @ first-use offset, name, type
```
`ApplyNames` replays them as they are (after every other directive, before `local`), which gives the
decompiler the inputs the named database had: the fresh import came back to 70 generic (64 live), and
the remainder are committed-but-unnamed temps (`local_D5w_46`) the dump skips. So: name with `local`
lines and `reapply.sh` (or in the GUI), then `dump_locals.sh` and delete the `local` lines; rename a
variable later by editing its `arg`/`lvar` name field. A `sig` line overrides a `proto` for the same
function. Storage is `VariableStorage`'s serialization; a `HASH:` local is a decompiler temp with no
register or stack home, matched by a hash of its data flow, so it replays only while the code before
it decompiles the same way.

`pre` is one per address, like `cmt`. Use `cmt` for what a function does, `pre` for why a statement inside it does what it does.

**Code the analysis missed, and functions it invented.** Two directives fix the listing itself; `ApplyNames`
runs every `nofn` before anything else and every `code` after the `fn` lines:
```
nofn 0x1e3d2 <why>                    # drop the function auto-analysis started here and clear what it disassembled
code 0x1e782 0x1e55e 0x1e982          # disassemble from 0x1e782, add it to the body of the function at 0x1e55e,
                                      # and reference it from the computed jump at 0x1e982 (optional third field)
```
`nofn` is for a phantom: FMP's `$1E3D2` holds the four bytes `"%s"` of a format string, which the analysis decoded as
a 6-byte instruction running into `strip_extension` at `$1E3D6`, so the `fn` line there failed silently and the listing
showed `FUN_0001e3d2`. `code` is for a block reached only through a computed jump, which the analysis leaves as
bytes ("N bytes, not code"): a `jmp (d8,pc,d0.w)` switch whose word table it did not follow (`file_selector`'s 13
buttons; once the cases are code and referenced, the decompiler rebuilds the `switch`), or a handler entered by
pushing its address and `rts` (the IKBD driver's packet table). The decompiler still reads a pushed address + `rts`
as a return, so for those the listing is the source; label each handler with a `var` line.
`code` leaves a subroutine the new block calls, if it was not code yet, as a function of its own; it reports
(`code: ... is not in ...`) a block that is already another function's or orphan code instead of moving it; and
`nofn` clears only what no other function owns. On a reapply both find their work done and change nothing.
A body that stops short although it falls through ("Failed to disassemble at X due to conflicting data at X+2" in
Ghidra's error bookmarks), under an `fn` line as under a `code` one, had data typed inside an instruction. In
EMBLEMES.TOS it is `move.w #1,-(SP); jsr abs.l` (`3f3c 0001 4eb9 ...`): at the 0x10000 base the long in the middle,
`0x00014eb9`, is an image address, and auto-analysis made it a pointer (`file_selector` at `$1197A` and `$11A8E`, two
TOS bindings); `strip_extension`'s `unlk; rts` had become the start of the string `"N]Nusansnom"`. A `code` line at
the stop point resumes it: when the disassembly fails, `code` clears the data under the instruction's longest span
(10 bytes), prints what it cleared (`code: X: cleared ...` in the reapply log) and tries once more. A real item
cleared that way (the string after the `rts`) keeps its label only if a `var` line gives it one.

**Reading by module.** Put a `modules.txt` next to `names.txt` and `reapply.sh` also splits the
export into one `.c`/`.h` per module under `decomp/` (`tools/split_decomp.py`). A compiler emits a
source file as one contiguous run of functions, so the original files are address ranges; the map is
one line per module start (`0x1013a game  main, game loop, turns`). Each `.c` includes the headers of
the modules it calls, so a wrong boundary shows up as a header pulled in where it does not belong.
Indented lines under a module line are its notes -- how the file's parts fit together -- and open
the module's `.c` as a comment block: the place for what no single function's `cmt` can say.

**Recovering GUI edits.** If you rename in the CodeBrowser, run `dump_names.sh`
(→ `out/names_dump.txt`), diff against `names.txt`, and merge new/changed lines back —
`names.txt` stays the source of truth and survives a future re-import.

**Two executables, one library: port names instead of re-reading.** A game shipped as several
programs (a main `.PRG` that `Pexec`s a helper, an editor beside the game) links the same
library/runtime into each, byte-identical except for the relocated longwords. Keep one Ghidra
project per executable (each has its own image and addresses), name the shared code once, and port:
```bash
python3 tools/port_names.py SRC.PRG src/names.txt src/decomp.c DST.PRG dst/names.txt --shared >> dst/names.txt
```
A body matches only where the target has fixups at the same relative positions, so short code does
not port by chance. Names reached through a matched body's reloc slots, and identical copies paired
by address order, come out tagged `# ctx`. `--shared` adds comment lines listing *unnamed* functions
both programs share — name them in either project and re-run. (Full Metal Planète: `FULL.PRG` →
`EMBLEMES.TOS`, 52/55 named functions ported, 50 more shared bodies found.)

## Line-A opcodes (`$aXXX`) — one word can hide a whole program

**Symptom.** Auto-analysis finds a handful of functions in a 40 KB program, and the log
carries `WARN Decompiling <addr>, pcode error at <addr>: Unable to resolve constructor`.
On ZYNAPS17.PRG that was **44 functions** found, `_start` exported as 16 bytes, and 1 of
its 4 trap sites annotated.

**Mechanism.** The 68000 has no instruction in the `$Axxx` row — it takes the Line-A
exception, which TOS routes to its graphics API (`$a000` init, `$a00a` hide mouse, … see
[`tos-os-calls.md`](tos-os-calls.md), "Line-A"). Games call them inline, mid-function.
Ghidra's 68000 SLEIGH has no constructor for `$aXXX`, so **disassembly halts at that
word**. Zynaps' `_start` hides the mouse at `0x10010`, five instructions in; everything
reached through its ~150 `bsr.w` calls stayed undiscovered.

**What `LineAResolve` does.** For each instruction whose fall-through lands on an
undisassembled `$aXXX` word: define the word as 2-byte data with an EOL comment naming
the call, give the *preceding* instruction a fall-through override past it
(`Instruction.setFallThrough`), disassemble from the next word, and — after the fixed
point — recompute the body of the function the site sits in with
`CreateFunctionCmd.fixupFunctionBody` (a body is frozen when the function is created, so
without this `_start` still exports as 16 bytes). Repeated until no new sites appear.

**Limitation — the C can be positively WRONG, not merely incomplete.** The override
models the Line-A call as a **no-op**, but a Line-A call destroys `d0`–`d2`/`a0`–`a2`, and
`$a000` *returns* the Line-A variable block in `a0` (font header in `a1`, tables in `a2`).
So

```
lea   tbl,a0
dc.w  $a000        ; a0 := Line-A variable block
move.l 2(a0),d1
```
decompiles as a read of **`tbl+2`** when the hardware reads `Line-A_var_block+2`. Never
trust `d0`–`d2`/`a0`–`a2` across a site without reading the comment the script leaves
there — a pre-comment at the resume address, so it lands in `decomp.c`, not just in the
GUI listing (the decompiler's EOL-comment option is off by default). A site whose
registers are all reloaded before use — Zynaps' single `$a00a` — is unaffected. What you
get either way is a `_start` that decompiles end to end instead of truncating.

The script also reports any `$a00x` word it could **not** resolve: one that a branch or
call jumps straight to, which the fall-through detection does not cover. It requires an
incoming flow reference before reporting, because a value-only sweep is nearly all false
positives — on `JOUST.PRG` it flags 4 words, every one of them a sprite bitmap row.

**Result on Zynaps** (`bash atari_reverse:projects/zynaps/run.sh`):

| | before | after |
|---|---|---|
| functions | 44 | 159 |
| trap sites annotated | 1 | 4 (every real one) |
| `decomp.c` lines | 1,416 | 8,273 |

The remaining trap sites a linear sweep reports are not misses: three are ASCII inside
string tables (`"CODING"` → `4e47` = `trap #7`), and the XBIOS `Xbtimer` at `0x16abe` sits
in a routine with **no reference anywhere in the image** — dead code no flow-based
analysis can reach. Chase those by hand in the GUI, not by seeding from a linear sweep.

## Gotchas

- `run.sh` **re-imports and wipes names** — only for the first bootstrap; iterate with `reapply.sh`.
- If `ApplyNames` reports fewer applied than expected, an `fn` address may be data or an
  unreached jump target; it disassembles+creates then, but verify it landed.
- **An `fn` line CREATES the function, so a bespoke seed script is redundant.** Where no function
  exists at the address, the `fn` arm clears any bogus data auto-analysis laid across the entry,
  disassembles and creates it. So the "Extra pre-scripts" seed above needs no new Java: a
  one-line file (`echo 'fn 0x16d8e FUN_00016d8e' > out/seed_functions.txt`) run through
  `ApplyNames` ahead of analysis is the whole mechanism. Write the seed under Ghidra's **default
  `FUN_` name**, so the DB carries no name `names.txt` does not.
- **`ApplyNames` REPLACES, so a second `cmt` for one address DELETES the first.** The file is read
  strictly top to bottom and the `cmt` arm is `setPlateComment(addr, …)` — a set, with no dedup and
  no address index — so for any address carrying two `cmt` lines the **last one in the file wins**
  and the earlier prose is gone from the DB. `fn` and `var` are last-wins too, but a name overwrite
  is visible where a plate-comment overwrite silently deletes text that exists nowhere else. Check
  before and after every naming pass, and especially after merging a wave's proposals:

  ```bash
  awk '/^cmt /{print $2}' projects/<name>/names.txt | sort | uniq -d   # must print nothing
  ```
- One program per project keeps `-process <PROG.PRG>` unambiguous.
- **`<decompile failed: Low-level Error: Cannot properly adjust input varnodes>`** on a C function
  whose prologue is a plain `link a5` usually means 2-byte stack arguments. A 16-bit-int compiler
  packs a word at `8(a5)` and a long at `10(a5)`, and often reads the pair at once (`move.l
  8(a5),-(a7)` to forward a column/row) or a byte inside a word (`btst #0,9(a5)`); the default
  68000 convention gives every parameter a 4-byte slot and cannot reconcile them. Commit a
  custom-storage signature read off the asm: a `proto`, or `sig`/`arg` lines when the function
  returns a value (`sig 0x1f670 custom __stdcall register:00000002:2 /short` + `arg 0x1f670 0
  Stack[0x4]:2 type /short` + `arg 0x1f670 1 Stack[0x6]:4 list /byte *`; `8(a5)` is `Stack[0x4]`).
  Full Metal Planète: 24 of 26 such failures decompiled after it, and the bodies showed that a good
  number of the blind-written names were wrong. What it does not fix is a body that jumps through a
  vector Ghidra cannot follow (`jmp -0x7ffe(a4)`).
- **Register-argument runtime helpers** (`lmul32`, `ldiv_signed`: d0/d1 in, d0 out) show as
  `lmul32()` at every call site, their operands lost, until they get register signatures (`arg
  0x28da8 0 register:00000000:4 a /int`, D1 = `register:00000004:4`). The call sites then read
  `lmul32(col, 0x18)` and `ldiv_signed(unit - _unit_table, 0x10)`, the unit number.
- "Unable to resolve constructor" has two causes: a Line-A `$aXXX` word (above), or a
  68010/020/030 instruction — for the latter, re-bootstrap with the `MC68030` processor.

→ Next: [`methodology.md`](methodology.md) for how to choose names.