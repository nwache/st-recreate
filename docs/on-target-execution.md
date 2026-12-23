# Running the Reconstruction On Real Hardware

The differential harness proves your reconstructed C produces the **same memory image** as the
original, instruction-for-instruction, against the Musashi oracle. That is a strong guarantee — but
it is not the same as "the game runs." The last mile is compiling the verified cores back into a
standalone GEMDOS `.PRG` and running them on a real 68000 (Hatari, or hardware). This doc is about
that step and the class of bugs that **only** appears there.

The reference builds in this repository are Full Metal Planète's (`projects/fmp/recreate/atari/`): the splice (the
original with its verified functions replaced, `splice/`), the standalone program (`standalone/`) and the release,
an ordinary relocatable program (`release/`); each has a README. An OS seam can go through the linker or through the
**include path** (the kit's `os_*` helpers are `static inline`), and the kit's staged files can be kept on target or
replaced by real GEMDOS.

**It is a long file, so here is what is in it.** *Getting there:* the harness's blindness and
[measuring it before you choose what to port](#measure-the-blindness-before-you-choose-what-to-reconstruct);
[the seam pattern](#the-seam-pattern) and the two ways a seam leaks. *What goes wrong:* the
[bug taxonomy](#bug-taxonomy). *Going faster:* [sizing the gap](#sizing-the-gap-in-class-13--the-ways-a-cost-instrument-lies),
[the asm twin](#the-asm-twin--the-originals-own-instructions-inside-the-port) and its inverse,
[the splice](#the-splice--the-ports-c-inside-the-originals-own-program),
[fitting the machine](#fitting-the-machine--measuring-a-memory-budget-instead-of-assuming-one).
*Proving it:* [the six observable surfaces](#the-observable-surfaces), the
[diagnostic toolkit](#diagnostic-toolkit), and
[making two runs of two binaries comparable](#making-two-runs-of-two-binaries-comparable).
*Changing it:* [verifying a fix without breaking verification](#verifying-an-on-target-fix-without-breaking-verification)
and [adding behaviour on purpose](#adding-behaviour-on-purpose--the-deliberate-divergence).

## The core insight: the harness is blind to everything the oracle models as a no-op

The oracle services hardware and OS the game touches with *fixed, image-only semantics* (see
`os.h` / `tos-os-calls.md`): a palette write, a `Vsync`, a `Dosound`, a non-blocking console poll —
all return a modelled value and touch **no image bytes**. That is exactly what makes the
differential test clean. It is also exactly what the test **cannot see**. Anything whose only
effect is off-image is invisible to verification:

| Dimension the harness ignores | Why it's invisible | Bites you on-target as… |
|-------------------------------|--------------------|--------------------------|
| **Hardware timing** (`Vsync`, interrupt cadence) | modelled as a no-op returning 0 | animations run at full CPU speed; interrupt-driven work (sound) starves |
| **Endianness / codegen** | the `.so` and the PRG produce identical *values*, just at different cost | 4–8× slowdown from byte-shuffle or call-heavy inner loops |
| **Trap/ABI glue** (the target's trap wrappers) | not exercised by the harness at all — the oracle models the trap directly | wrong register/stack slot → silent no-op or hang |
| **Real OS/hardware behaviour** the model simplifies | oracle returns a constant (e.g. console = "no key") | a path that "can't happen" in the model does happen live |

**Working rule:** every one of these is a real bug surface with **zero test coverage**. When
on-target behaviour diverges from the harness-verified image, suspect one of these four dimensions
before you suspect the reconstructed logic — the logic is the one part that *is* verified.

### Measure the blindness BEFORE you choose what to reconstruct

That blindness is not uniform across a program, and its distribution decides the reconstruction
order. Measure it first: read every hardware access out of the Ghidra DB (a scan over each
function's instructions and their memory references), sort each function into a tier by what the
oracle would do with it, and close the tiers over the call graph. (This repository does not carry
such a scan.)

The tiers are the shim's own behaviour, restated per function:

| tier | the oracle's behaviour | what a green differential means |
|---|---|---|
| T0 CLEAN | no off-image access | it means what you think |
| T1 PSG_WRITE_ONLY | the modelled write ledger (PSG bytes, `Dosound`) captures it | verified, including the off-image effect |
| T2 SEEDED_READ | a byte read of an address either seeded model owns — the PSG read-back port, or one of the modeled hardware bytes (`os.h`'s `OS_HW_*` set: MFP GPIP, shifter sync, the shifter's two video-counter bytes, the IKBD ACIA's status and data, and the opt-in MFP and DMA/FDC groups) — is **served** from a file the case declares (`psg_seed=` / `hw_seed=`) and recorded in an ordered ledger both sides keep | verified — the value is a declared input, and an undeclared one is refused, never guessed. What it costs is a **case obligation**: the case must say which machine it means, and a byte the machine changes on its own is declared once per read (one byte, or a SEQUENCE of them) |
| T3 HW_WRITE_ONLY | the write is silently dropped, seeded bytes included | the memory effect is verified; **the hardware effect is untested**. A later read of an address the run WROTE is refused as stale, which no declaration can fix |
| T4 HW_READ | the read returns 0, on BOTH sides — for every address **outside** the two modeled sets | **falsely green** if a branch depends on it; merely incomplete if not |
| T5 HARD_REJECT | the run is refused, and no mode lifts it | not verifiable at all |
| T6 UNMEASURABLE | the code cannot be read statically (self-decrypting protection) | there is no source text to port |

A 16/32-bit read taking a seeded byte in is **T5**, not T2: the model would have to fabricate the
register beside it, so it is recorded and refused, and no seed lifts it.

**T4-with-a-branch is the tier to hunt.** T5 announces itself — the run fails, loudly, and so does a
T2 whose seed the case forgot to declare. T4 does not: the same wrong value reaches both sides and
the diff agrees on a fiction. That asymmetry is the whole point of the lattice — a tier that *stops*
you has already done its job, and the dangerous tier is the one that lets the run finish. Telling
"steers a branch" from "stored and ignored" needs dataflow from the read to the first conditional
branch that consumes it, not a count of operands. Two shapes of what it costs:

* A `$ffff820a` 50/60 Hz music-tempo branch is invisible to a whole differential that answers 0 for
  it, and surfaces only on real hardware. (It is T2 now: the sync register is in the seeded set.)
* A `btst #5,$fffa01 / bne` poll for FDC-done reads an **active-low** line, so a permanent 0 reads as
  *"already finished"*: under the oracle the poll returns success on its first status test, having
  moved not one byte. **Then measure the layer above before you generalise it** — the driver's
  command entries can reject that fabricated status and report failure while mutating driver state,
  so "the driver reports success" can be true of the polls and false of the driver. A T4 read makes
  the code believe a fiction; which fiction, and what each caller does with it, is a separate
  measurement per entry point. The live T4 cases today are the FDC/DMA status registers when a case
  leaves them undeclared, because a per-run seed cannot express a register that must CHANGE between
  two reads unless it is given as a sequence.

Rules the measurement itself has to follow:

1. **Use the disassembler's reference model, not an operand scan.** A noticeable share of hardware
   accesses are register-indirect (`lea $ff8240,a0` then `clr.l (a0)+`) and an operand scan sees
   none of them. Cross-check the total against a linear sweep of the *whole* image and explain
   every difference — a sweep sees code the disassembler never reached, and manufactures hits
   inside data and ciphertext.
2. **A tier is a property of the code, not of a run.** A T5 function comes back green on any run
   whose data never reaches the offending access. Verify the tier empirically on a chosen case, and
   say which case.
3. **State the coverage of the measurement as loudly as its result.** If the disassembler only
   reached half of what you believe is code, every tier total is a statement about that half.
4. **The CALL-GRAPH half is a claim about the calls Ghidra RESOLVED, not about the calls the code
   makes.** The scan closes each tier over its call graph, so a missing edge understates a
   function's closure exactly the way a missed operand understates its hardware use — and it
   understates it *silently*, as "clean, one callee, port it".
   * **Keep an unresolved-call ledger beside the edges.** A call the scan could not resolve must not
     be dropped: emit it as an "indirect" record (function, instruction, text), with the standing
     warning that a transitive tier is a LOWER bound wherever one appears. A one-callee function
     whose indirect ledger is non-empty is not a one-callee function.
   * **The dangerous site is the one that appears in NEITHER ledger.** **Ghidra's 68000 sleigh models
     `jsr/jmp (d16,An)` one dereference too deep** (`68000.sinc` exports the operand as a MEMORY
     varnode and spells the instruction `call [operand]`), so constant propagation "resolves" the call
     to the four bytes STORED AT the effective address — an opcode, in no function — and a scan that
     walks the flow references drops the site silently, while `getFlows().length != 0` keeps it out of
     the indirect ledger too. The EA the propagator really computed survives as the instruction's READ
     data reference: when a computed transfer's pcode reaches its target through a `LOAD`, take the
     READ reference as the edge, and emit an indirect record whenever a computed transfer produced no
     row at all — **every call/jump in exactly one ledger** is the invariant to keep. (68000-specific
     by design: on x86 a `call [ebx+4]` dereference is genuine and this correction would be wrong.)
   * **A function can fall through into another.** A short "function" with no callees and no `rts`
     falls into the routine after it. Before porting anything the scan calls a leaf or a one-callee
     non-leaf, read the body to its `rts` and resolve every `jsr`/`jmp` in it by hand.
   Where a count of call *sites* is recorded, say which encodings the scan covered — `bsr.s/w/l`,
   `jsr`/`jmp` through `abs.l`/`abs.w`, `jsr d16(pc)` — and that a call through a register or a jump
   table is outside all of them.

## The seam pattern

Cores that only make sense with real hardware are written as a **seam**: a no-op (or modelled)
definition compiled into the harness `.so`, and a *strong override* linked only into the PRG that
does the real hardware work. This keeps the differential test byte-identical while letting the
standalone build talk to the metal. Three mechanisms:

- **A weak symbol**: the core defines the function `__attribute__((weak))`; the target's main file
  supplies a strong override the PRG linker prefers (a screen flip, a VBL wait).
- **Excluded-from-PRG file**: the OS glue is compiled into the `.so` but *omitted* from the PRG's core
  list; the target provides the real versions (joystick read, `Vsync`, console, `Setpalette`).
- **The include path**: a target-only directory placed first on `-I` shadows a kit header with the
  target's definitions (see 12b below for the one trap in it).

All give the same result: **one definition on each side, verified behaviour unchanged.** When you
add a seam, the core/no-op side must have **no image effect** (or the oracle-modelled effect) so the
differential test still holds; put the real trap/hardware poke only in the PRG override, and gate it
on supervisor mode if it touches supervisor-only I/O space (`$ffff8xxx`, `$fffffcxx`).

### Two ways a seam leaks the harness into the shipped program

A seam exists so the harness's version of a service and the machine's version can differ. The
failure worth naming is the reverse: something that exists **only** because the harness must
terminate, or must build twice, ending up compiled into the `.PRG`.

- **An off-target cap that reaches the target.** The kit's wait helpers give up after a fixed poll
  count, so a wait no test case released becomes a named refusal instead of a hung suite; on the
  machine the interrupt really does write the byte and the spin has to be unbounded, which is why a
  target build supplies its own uncapped versions behind the seam. A wait that cannot use the kit
  helper (one that interrogates the IKBD before each look, one that draws a whole frame) is tempted to
  **spell the cap in the CORE**, which the target build then compiles into the program: on iron it
  dismisses a screen after N polls with nobody touching the stick. Route every such wait through one
  give-up helper whose body the target build compiles away. **A bound that exists for the harness
  belongs behind the seam; a core that spells one is shipping it.**
- **An `#ifdef` inside a header that every verified core includes.** It makes a *verified core compile
  differently between the two builds* — the one thing a containment gate is there to prevent, and the
  one thing it cannot see: the gate asks which headers reach which cores, not what the preprocessor
  then did with them. Make such a hook unconditional and let the build that wants nothing link an
  empty body. The same reasoning is why the containment check has to read the include *closure*
  (`gcc -MM`) rather than the `#include` lines.

A bound that legitimately differs across the two shores is a third shape and is not a leak, but it is
still a residual: see "Fitting the machine" below for the image-bounds helper whose two arms stop at
different addresses off target and on, and which is recorded as unpinned rather than argued away.

## Bug taxonomy

Each class below is a shape that ships green: the differential passes and the program is wrong, slow
or silent on the machine. Most were hit in a real build; a few are shapes a review caught before the
build that would have carried them shipped. The two leaks above belong with them.

### 1. Endianness tax — byte-shuffle accessors on a big-endian target

The image is a flat byte array indexed by Ghidra address; multi-byte fields go through `be16`/`be32`/
`wr16`/`wr32` (`tools/recreate_kit/include/machine.h`) to preserve the 68000's big-endian order. On the **little-endian
host** (`.so`) those must assemble each word byte-by-byte. But the **68000 target is itself
big-endian**, so there the same helpers are just aligned `move.w`/`move.l` — yet a naive
byte-by-byte definition still compiles to an `lsl #8` shuffle on *every* field access in *every*
draw/blit routine.

- **Symptom:** uniform ~4× slowdown, independent of any one function.
- **Diagnosis:** `m68k-elf-objdump -d game.elf | grep -c 'lsl.*#8'` — hundreds of shift chains =
  every access is shuffling bytes.
- **Fix:** `#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__` → native `*(uint32_t*)ptr`; keep the byte
  assembly on the little-endian host. Harness untouched, PRG smaller, shuffle gone. (These
  accesses must be even-aligned — the original ran on a 68000, which faults on misalignment.)

### 2. Missing hardware timing — unpaced Vsync loops

The original paces animation loops to the 50 Hz vblank with `Vsync` (XBIOS `$25`). The oracle models
`Vsync` as a no-op with no image effect, so the readable reconstruction often *omits it entirely* —
correct for the diff, wrong on-target.

- **Symptom (two faces of one cause):** the animation is a blur, **and** interrupt-driven work
  (e.g. the 50 Hz VBL sound driver) audibly stutters — the unpaced loop hammers the CPU and
  starves the interrupt.
- **Diagnosis:** find the loop's origin in the disassembly and look for `trap #14` with `#$25`
  pushed near the `dbf`. If the C loop has no matching pacing call, that's it.
- **Fix:** add a `vsync` seam (no-op in harness, real `Vsync()` in the PRG) and call it the same
  number of times per iteration the original does.

### 3. Trap/ABI glue bugs — invisible to the harness

The target's trap wrappers are pure PRG code; the oracle never runs them (it services traps
directly). So a wrapper that mishandles the calling convention has **no test coverage at all**.

- **The argument half.** A `Crawio(short w)` wrapper that reads its argument with `move.w 4(%sp)`
  reads the wrong word: the SysV m68k ABI passes `short` in a 4-byte slot, so on the big-endian stack
  the value is the **low** word at `6(%sp)`. `Crawio(0)` *writes* a NUL and returns 0, so every
  console poll silently does nothing.
- **Symptom:** a whole input/OS feature is inert (no crash, no hang — it just does nothing).
- **Diagnosis:** disassemble the call site (`pea ff` pushes a *longword*) next to the wrapper; check
  which half of the 4-byte slot the wrapper reads, against a wrapper that works.
- **Fix:** read the longword and use its low word.

**The register half of the same class, and it is the one that bombs.** GCC's m68k SysV ABI treats
`%d2-%d7`/`%a2-%a6` as callee-saved and caches live values in them across a call to a wrapper; TOS
preserves only `%d3-%d7`/`%a3-%a6`. So **`%d2`/`%a2` are exactly the pair the compiler expects to
survive and TOS may destroy**, and every wrapper must `movem.l %d2/%a2,-(%sp)` around its `trap`
(`Ikbdws`, for one, returns with `%d2` changed).

- **Symptom:** hardware-only. One live variable in the *caller* is corrupted, so the fault surfaces
  far from the wrapper and never in emulation, because a given TOS build may leave a benign value in
  the pair. The oracle cannot see the class at all: it services traps in-process and clobbers
  nothing.
- **Diagnosis:** read every routine in the `.s` that contains a `trap` and check for both halves of
  the `movem` pair. Note the argument offsets move with it (+12 rather than +4 for the first arg).
- **Fix, and the surface that keeps it fixed:** save the pair — and add a **source scan to the
  build** that fails when a routine containing a `trap` does not, since nothing else in a project
  can see it. A game-agnostic scan walks each routine from its label to the NEXT label (not to its
  first `rts`, which would leave everything past a guard clause unread), flags one that traps *and
  returns* without both halves of the pair, asserts the COUNT of wrappers it evaluated so a rotted
  pattern reds rather than passing vacuously, and proves on every run that it can fail by re-running
  over the source with the save halves stripped and again with the restore halves stripped. (FMP's
  trap wrappers are hand-written assembly in one file, `projects/fmp/recreate/atari/splice/tos_trap.S`.)

### 4. Compiler-vs-asm codegen — call-heavy inner loops

The readable cores lean on `memcpy`/`memset` and small helpers. GCC does **not** always inline a
fixed-size copy: a per-cell `memcpy` in a fill/blit loop becomes a `jsr` with three stack pushes
*per cell* where the original did it as an inline `move.l` loop — a full-screen clear becomes
thousands of calls every frame.

- **Symptom:** one screen/mode is disproportionately slow.
- **Diagnosis:** `objdump -d` the hot function; a `jsr <memcpy>` inside a tight loop is the tell.
- **Fix:** copy the fixed-size cell inline (e.g. two `wr32(dst, be32(pattern))` — native `move.l`
  on-target, byte-order-safe on the host). Keep it expressed through the `machine.h` accessors so
  the diff stays byte-identical.

### 5. Off-image OS services the game *relies on for output* — dropped as no-ops

The oracle models an OS call that has no image effect as a no-op, and the reconstruction faithfully
drops it. That is correct for calls whose effect really is irrelevant — but wrong when the call **is**
the feature. If it produces no image bytes, the differential test passes whether the call is there
or not — so it silently isn't.

- **The shape:** sounds played not through the game's own driver but by handing XBIOS **`Dosound`**
  a command list, which TOS's per-VBL `Dosound` engine steps to drive the YM2149. All of it is
  off-image: `Dosound` writes the chip, not RAM. A reconstruction can drop the call (verified without
  it), and separately a VBL install that replaces TOS's `_vblqueue` drops the routine that *steps*
  `Dosound`. Independent "no image effect" omissions, one silent feature.
- **Symptom:** a specific sound (or other pure-hardware output) is missing on-target while everything
  routed through reconstructed code works. Nothing in the diff is wrong.
- **Diagnosis:** capture the *original* PRG's hardware trace and diff it against ours at the same
  moment (`hatari --trace psg_write --trace-file`). A register the original writes and we never do
  (the envelope shape, say) localises the missing service. Then find the data it consumes (`Dosound`
  lists are const bytes in the image: `07 fe 08 10 … 0d 0e … ff`) and the trap that feeds it.
- **Fix (PRG-only, harness stays byte-identical):** add the real trap wrapper (`Dosound` = XBIOS 32),
  **preserve** the TOS `_vblqueue` entries the original keeps (so TOS's stepper runs), and issue the
  call where the original does — the seam pattern, applied to an *action* rather than a value.
- **Working rule:** when reading a reconstructed function, treat every dropped/no-op OS call as a
  question — *"is this call's only effect off-image, or is the off-image effect the point?"* A
  `Dosound`, a `Cconout`, an `Ikbdws`, a palette poke to an unchecked register: each may be carrying
  behaviour the test is blind to. The coverage-gap report in the toolkit below finds them up front.

### 6. Codegen again — an addressing mode whose semantics the compiler and the 68000 disagree on

Class 4 is about code that is *slow*. This one is about code that is **wrong**, emitted from C that
reads correctly, in the one place the harness can never look: a loop over hardware registers.

- **The shape.** A VBL handler loading the 16 shifter colour registers with
  `for (i = 0; i < 16; i++) pen[i] = be16(table + 2*i);`, `pen` being a `volatile uint16_t *` at
  `$ffff8240`, can be folded by GCC to one instruction — `move.w (%a0)+,(%a0,%d0.l)`, with `%d0`
  pre-biased by `$ffff8240 - table`. On the 68000 a `MOVE`'s **destination** effective address is
  computed *after* the source operand's postincrement, so every pen lands one register high and the
  sixteenth write goes to `$ffff8260` — the **resolution** register.
- **Symptom:** the machine hangs, and *which* machine matters — TOS 1.04 dies on the spot, EmuTOS
  absorbs it. Nothing in the diff is wrong, and the C is not wrong either.
- **Diagnosis:** `objdump -d` the handler and look for one instruction using the **same address
  register** in a postincrement source and an indexed destination. It is the shape, not the target,
  that is suspect; scan the linked program for it in the build (`docs/gotchas.md`, "Speed", has the
  `move.l` variant).
- **Fix:** don't write hardware registers through a walked pointer at all. Where TOS has a
  variable for the job, use it: one longword into `_colorptr` (`0x45a`) *is* a palette load, done by
  TOS's own VBL — which is all XBIOS `Setpalette` does, and it is legal from an interrupt where the
  trap is not. Where there is no such variable, **hide the pointer from the optimiser**: passing it
  through an empty `asm` constraint (`static void *opaque(void *p) { __asm__("" : "+a"(p)); return p; }`)
  stops the fold. **`volatile` does NOT** — the fold is a choice of *addressing mode*, and GCC still
  emits exactly the one store the source asked for. Assume any compiler-visible copy between two
  fixed addresses can become this instruction.
- **Working rule:** **run the smoke tests on more than one TOS ROM.** It costs one environment
  variable. EmuTOS is forgiving in ways real TOS is not; the two disagreeing is a finding, and the two
  agreeing byte-for-byte is a much stronger green than either alone.

### 7. The exits the reconstruction reports but its caller drops

The original leaves a routine by a `jmp` that abandons the stack, or by a `Pterm` that ends the
process. Neither has a post-state to diff, so the reconstruction returns a RESULT CODE instead —
and its caller ignores it, faithfully, because in the original the routine that took such a path
never came back and the next line was never reached. The differential is perfectly happy. On target
the game then cannot be quit or restarted at all, and the loop simply carries on.

- **Symptom:** a whole control-flow feature (quit, restart) is inert on target, and there is nothing
  wrong with any reconstructed function.
- **Diagnosis:** grep the reconstruction for result codes whose names say "never returns"
  (`*_QUIT`, `*_RESTART`), then look at who calls them. A caller that discards one is a feature the
  PRG owes.
- **Fix:** the shim finishes the exit from the only place it gets control — the OS seams the cores
  call, since the entry point never returns. WATCH the key rather than intercept it, so the verified
  tail still runs: note the key at the console seam, wait for the quit routine's own first trap to
  confirm the tail is running, and act at the NEXT seam of any kind. Cost: the exit lands one frame
  later than the original's jump. A restart needs an actual unwind (`longjmp`) back to a `setjmp` in
  the shim, which then re-enters the verified entry point.
- **Two traps inside that fix:**
  * **hand the machine back on EVERY exit path.** Anything installed into TOS — KBDVBASE vectors,
    the `_vblqueue`, `conterm`, the screen base, the palette — outlives the process, and an IKBD
    handler still chaining out of freed memory halts the machine about a second after `Pterm`. It is
    invisible while the program runs, so **let the emulator run on past the exit and assert on what
    it reports** (`--run-vbls` plus the exit status) instead of stopping at the dump.
  * **a freestanding build has no `setjmp`.** Writing one is ten instructions, and two details are
    not optional: save the RETURN ADDRESS into the buffer rather than trusting the stack slot it sat
    in (that slot is dead the instant `setjmp` returns and every later call reuses it), and declare
    it `__attribute__((returns_twice))` or GCC compiles away the second return.
- **Working rule:** the reconstruction's honesty about not returning becomes the PRG's bug list.
  Every result code a caller drops is a feature the shim owes, and the shim's version of it is
  necessarily *later* than the original's — say where, and by how much.

### 8. Memory-equal is not display-equal — the video base register's missing low byte

Every comparison a differential harness makes is against MEMORY. The user looks at a SCREEN, and on
this hardware one register sits between them. It is the most complete blind spot in the method: a
byte-identical framebuffer, a byte-identical palette, and a wrong picture.

- **The mechanism.** An STF's video base register has no low byte — `$ffff8201`/`$ffff8203` hold bits
  23-16 and 15-8, and there is no `$ffff820d` (that is the STE's). An address handed to `Setscreen`
  that is not 256-byte aligned is TRUNCATED, and the shifter displays from up to 255 bytes below
  where the program draws. ST low-res interleaves plane0..plane3 word by word, so the remainder
  mod 8 decides the symptom: a multiple of 8 slides the picture by whole 4-plane cells, anything
  else PERMUTES THE BITPLANES — shapes intact, colours systematically remapped.
- **Symptom:** a user says "the planes/colours are shifted" while every check you own is green.
- **Why section alignment does not fix it:** GEMDOS loads a `.PRG` at whatever the TPA gives, and
  that is not 256-aligned (and differs between TOS 1.04 and EmuTOS), so alignment *inside* the image
  says nothing about the absolute address. An `__attribute__((aligned(256)))` on the buffer does
  align it within its section, and is simply **irrelevant**, because the section's own base is
  unaligned at run time. Do not go looking for a linker script to blame: if yours uses
  `SUBALIGN(1)` in `.bss` so that BSS abuts text+data (which GEMDOS requires), that is doing a
  different and necessary job.
- **...but `SUBALIGN(1)` has a fault of its own, and `-ffunction-sections`/`--gc-sections` sets it
  off.** Packing `.bss` at BYTE granularity does not just abut it to text+data — it strips the word
  alignment the 68000 requires of every `move.w`/`move.l`, so a longword datum lands on an ODD
  address whenever the object before it has odd size, and the program dies at its first store to it
  with an **Address Error**. Nothing in the C defends against it: `SUBALIGN` overrides a variable's
  own `__attribute__((aligned))`. A tree can be even by luck for years and then fault because an
  unrelated edit moved `.bss` by one byte — and `--gc-sections` re-rolls that dice EVERY build.
  `SUBALIGN(2)` keeps the abutment (the dot is already aligned when `.bss` opens) and costs at most
  one padding byte per object. Two more things to expect from that flag pair on m68k-elf binutils:
  `ld` drops the relocations of the sections it discards, so `--emit-relocs` leaves nothing stale for
  a `.PRG` wrapper — but the fixup count **RISES**, because a reference between two functions that
  shared one `.text`, resolved by the assembler with no relocation, becomes an absolute 32-bit
  reference once the two are in different sections.
- **Fix:** reserve slack and round the buffer's base up at RUN TIME, then hand that to `Setscreen`.
- **Assert it every boot:** `Setscreen`, a `Vsync` (TOS applies it from its own VBL), then
  `Physbase()` — and compare the read-back with what you passed. They are equal only if the address
  was aligned.
- **And witness the rendered picture at least once.** Hatari's debugger `screenshot <file>` drives
  the emulator's real video path, so a PNG of your run and one of the original at the same frame
  anchor is a display-level comparison. Control it by deliberately misaligning the screen: every
  memory check must still pass and the picture must not.
- **A PNG comparison is a comparison of the ENCODER'S CHOICES as well as the pixels, and three
  Hatari settings decide whether it can succeed at all:**
  * **`--frameskips 0`.** Under `--fast-forward` Hatari still emulates every frame but does not
    RENDER every frame, and `screenshot` grabs the last *rendered* surface — so without this a
    capture returns whichever frame happened to be drawn, and no two runs agree.
  * **`--drive-led off`, not just `--statusbar off`.** With the statusbar hidden Hatari draws a small
    activity LED **in the top-right border**, i.e. inside the photographed area. If one side touches
    a disk and the other does not, the picture differs by a coloured rectangle that is emulator
    chrome — and worse, the extra colours push Hatari's PNG writer from a palette image (colour type
    3) to a truecolour one (type 2), so the two files can never match byte for byte whatever the
    pixels do. **A colour-type difference in the IHDR is the tell**: it means the comparison was
    never about the game.
  * **Stop-then-shoot.** The display surface is built scanline by scanline, so a capture taken where
    an anchor happens to fire mixes that frame with the one before. Break at the anchor, then arm
    `b VBL > VBL :once` (Hatari substitutes the expression's current value on the right, so this
    reads "the next vblank") and photograph from *that* breakpoint's action file.
  With all three, measure rather than assume: run each side twice and diff the pictures per anchor.
  Assert only on the anchors that come back byte-identical on both sides — the rest are noise, and a
  green over them means nothing. The three settings account for the emulator's CHROME; they do not
  promise that a deep anchor is reproducible between two boots, so measure the residue.
- **A PALETTE-MODE PNG CARRIES THE PALETTE, so the rendered picture reads pens no pixel uses.** A
  colour-type-3 PNG's `PLTE` chunk is literally the shifter's sixteen colour registers ($000 →
  `(0,0,0)`, $777 → `(238,238,238)`). A truecolour (type 2) image encodes only the pixels that are
  drawn and carries no such table. So the same fault — one corrupted pen — is invisible to a
  truecolour capture and visible to a palette one, and **removing the LED makes the rendered surface
  strictly more sensitive rather than merely cleaner.** If your project has a control that says a
  palette fault leaves the picture alone, check the IHDR colour type before believing it.

### 9. `Super(0)` / `Super(ssp)` is not a balanced pair — TOS returns on the USP it froze

**The bug.** The standard supervisor wrapper is `ssp = Super(0); …; Super(ssp);`, commented
"balanced pairs only". It is not a pair. **TOS returns to user mode on the USP as it stood when
`Super(0)` ran, and does not reload USP from the supervisor stack.** So the unwind is correct only
while the compiler leaves `%sp` at the same depth at BOTH call sites — and m68k GCC defers and
combines argument pops, so it very often does not.

**How it presents, which is the worst part.** Add one call ahead of the `Super(0)` and the two
depths diverge by a few bytes, the `rts` after the second `Super` pops stale stack, and the program
dies — **after a clean teardown, with every read-back green and every record written.** The crash is
in the epilogue, so all the evidence a mode collects says the run succeeded. A build that measures
`USP == ISP` and reads that as correctness is reading the compiler's stack schedule.

**The fix**, one instruction: plant the USP yourself immediately before the trap that leaves
supervisor mode — `move.l %a0,%usp` with the SSP-to-be in `%a0` — so the value TOS returns on is the
one you chose rather than the one it happened to freeze. Any project using the plain wrapper is
*currently* lucky rather than *correct*: one inserted statement between its `Super(0)` and its
`Super(ssp)` reproduces this.

**The general rule this is an instance of.** *A wrapper whose correctness depends on where the
compiler left the stack is not correct.* Anything that captures machine state at one point and
restores it at another — supervisor mode, an interrupt mask, a vector — should restore from a value
it OWNS, not from one the ABI happens to preserve. And a teardown defect is invisible to every
surface that samples state before teardown, so the surface that catches this class is the exit status
and the machine-health scan of the log, not the record the program writes.

### 10. An entry register seeded from a dump — find its PRODUCER instead

**The bug shape.** A reconstruction that is `jmp`ed into inherits registers, and a port with no
registers has to get them from somewhere. Seeding one from a register dump of the ORIGINAL, measured
off the emulator at the boot's last instruction, is exactly right while the build is a DIFFERENTIAL
against that boot. **The moment a build claims to boot itself, that seed is the whole claim leaning
on the measurement it exists to retire**, and nothing in a green run says so: the number is correct,
so every surface stays green whether it was produced or copied.

**The method, and it is three cheap steps.**

1. **Census the writers.** Grep the disassembly for every instruction whose destination is that
   register (`,a5` at full width, `lea`/`movea`/`movem` alike) and intersect with what the entry path
   reaches.
2. **Check the ARM is taken, and say what forces it.** A `lea` behind a flag test is produced only
   when the flag's condition holds; a row that asserts the condition is what makes the register row
   mean anything.
3. **Ask the ORACLE.** A differential harness that hands back the oracle's exit register file
   (`emu.run`'s `REPORTED_REGS`) can be asked directly: run the entry routine's whole range from the
   program image and assert the register at the transfer — typically the `lea`'s own operand, a
   named constant the port already has.

**What that buys.** The build compiles the CONSTANT ITS OWN CODE NAMES, and the dump becomes a
WITNESS — cross-checked when one happens to be present, and explicitly not consulted when it is not.

**And say what the register is worth.** If no observable byte depends on its value (decremented and
read by nothing), measure that and write it down: it converts "we must get this exactly right" into
"we carry it because the original carries it", which is a different maintenance obligation.

**The general rule.** *Any constant a port takes from a measurement is a claim about the original
that nothing re-checks.* Find the instruction that produces it, name that instruction's operand, and
keep the measurement as a cross-check. If it genuinely cannot be produced — a value the machine
supplies rather than the program — say so where the seed is, and name the surface that would notice
if it drifted.

### 11. A live interrupt handler reading state whose PROTOCOL lives below a declared seam

**The bug shape, and it is a seam's second obligation.** Declaring a boundary (§"The seam pattern")
prices what the substituted code RETURNS. It does not price what that code did to shared state on the
way. A boot chain cut above a file loader excludes the floppy driver — but instructions inside that
driver can be a protocol with the rest of the program: a drive-select routine clears an idle
countdown as a disk operation starts, and the common exit arms it as one ends. The countdown's OTHER
end is the vertical-blank handler, which is on the reconstruction's side of the cut and is **live on
target**, and when the countdown expires it drops the drive-select lines on the sound chip.
Substituting the driver drops the protocol and leaves the handler running against a GEMDOS read that
told it nothing: the fuse expires mid-read, the read times out, and the boot reports a disk error.

**Why every host surface is green.** The protocol is *clear, then arm*. The arm overwrites the clear,
so a final-memory differential sees the same bytes whether the clear happened or not — the disarm is a
claim about WHEN, and a harness with no clock and nothing running concurrently cannot ask it.

**Why it is ROM-dependent.** It is a race, and the ROM's driver decides it: under Hatari the same
build can fail on EmuTOS and pass on TOS 1.04. A floppy mode that has only ever run on one ROM has
not tested this.

**How to find the class before it finds you.** For every routine inside a declared boundary, ask not
only what it returns but **what shared state it writes that something OUTSIDE the boundary reads** —
and read the excluded code far enough to answer. A `clr`/`move` pair on a global at the entry and the
common exit of an excluded subsystem is the signature. Interrupt handlers are where it bites, because
they are the one part of a reconstruction that keeps running while a substituted call is in flight.

**The pin shape, and it is two things.** First, a **trace-window row**: assert off the emulator's
ordered trace that the reconstruction makes no write to the shared hardware while the operation is
open — taking the union of the seam-level window (`Fopen`..`Fclose`, deterministic) and the
hardware-level one (a sector in flight, itself a race). Second, **a ROM the passes were not
running**: boot the same disk on two ROMs and refuse if they turn out to be the same one. A pin that
cannot fail on the machine that failed is not a pin.

### 12. A gate crossed by a poke is a gate whose input path never ran

**The bug shape.** A reconstruction that reproduces a boot's *continuation* (video mode, palette,
screens, vectors) can miss the few bytes in front of it: a routine that writes one command to the
IKBD's ACIA (`$12`, *disable mouse*) and returns nothing. It configures a peripheral, writes no image
byte, and every differential is green without it.

**Why it can be fatal rather than cosmetic, and this is the transferable half.** A device left in its
default mode does not merely behave differently — *it can route your input somewhere you are not
looking*. On a real ST, joystick 1's fire line and the mouse's right button are the same wire, and
while the mouse is enabled the 6301 reports a press as a **mouse packet** rather than as the joystick
report the game polls. The failure presents as "the joystick does not work" while the joystick works.

**Why every emulated pass is green, and this is the lesson the entry is named for.** Headless checks
cannot press a button, so they answer input waits by writing the awaited byte at the wait's own PC —
a legitimate technique, used on both sides of the differential, and it makes the gate observable while
leaving **everything upstream of the byte unexecuted**: the controller's mode, the device's report
format, the handler's decode.

**How to find the class before it finds you.** When you cut a boot into slices, **enumerate the
writes to device registers that no slice reproduces** — not the calls, the writes. A one-instruction
store to a peripheral is a configuration decision with no return value, so nothing downstream in a
host differential can miss it. Then, separately: list every wait your harness satisfies by injection,
and write down what that injection *skips*. That list is the part of the machine your suite has never
run.

**How the poke gets in, and why it must be fired ON the read.** Facts measured on Hatari 2.6.1:
**`--cmd-fifo` has no joystick event at all** (`hatari-event` accepts mouse buttons and keys), and a
key bound to the keyboard-as-joystick emulation (`--joy1 keys`) is *swallowed* headless. So the stick
cannot be pressed from outside the emulator at all, and poking the byte the game's own handler files is
the only door. **Poke on the gate's own read, not on a timer**: a loop that re-sends IKBD `$16`
(interrogate joystick) every pass has its real replies clear the same byte a few thousand cycles later,
so a timed write opens the gate in some runs and not others. A breakpoint on the `tst.b` that reads
the byte, with an action file that writes it and continues, removes the race — and it must not be
`:once` when the same gate guards every respawn. **Make the breakpoint report that it fired**, with a
`savebin` of one byte to a host path: the gate crossing becomes an *observable moment* the driver can
wait on instead of a delay it has to guess — which matters because the screen either side of a gate is
often the same picture.

**The pin shape, and its honest limit.** Two surfaces, because neither is sufficient. A **record
field** carrying the send's own verdict (did the transmitter go ready, or did the bounded wait spin
out) says what the program believed; a **trace row** over the emulator's I/O-write log says the byte
reached the register — exactly once, from a pc below the ROM (the ROM sends commands of its own), and
before the program drew anything. Prove both red, and note that they fail *differently*. **What
neither can do is exercise the input path**, because the emulator can only take real joystick events
from its host's window. That stays a runbook step — a build, a person and a documented fire key — and
saying so is more useful than a check that looks like coverage.

### 12b. `#include_next` from inside the shadow directory finds the shadow again

A partial shadow — a header that replaces some of a kit header's names and pulls the rest in with
`#include_next` — works for every file OUTSIDE the shadow directory and breaks for files inside it.

`#include_next "x.h"` resumes the search AFTER the directory the current file was found in. A
QUOTED include from a file that itself lives in the shadow directory finds its sibling by the
includer's own directory rather than through the `-I` path, so the preprocessor has no search position
to resume from: it restarts at the head of the path, finds the shadow again, the guard suppresses it,
and the kit's header is never read at all. Every constant it defines is then undeclared.

- **Symptom:** a shadow that has worked for months breaks the moment a second file in the same
  directory includes it — dozens of "undeclared identifier" errors inside the shadow itself, naming
  constants the kit header owns.
- **Fix:** use the ANGLE form, `#include <x.h>`, from inside the shadow directory. That makes the
  shadow be found through `-I`, which is the position `#include_next` steps past.

### 13. The port is byte-correct and three times too slow, and no surface sees it

Every other entry here is a WRONG BYTE somewhere. This one is not: the reconstruction computes
exactly what the original computes, the frame differential is zero bytes at every sampled frame, and
the game is unplayable anyway because it runs at a fraction of the speed. **Nothing in a differential
harness can see it** — the oracle has no clock, `make test` compares memory and store streams, and on
target a slower frame draws the same pixels because a frame-locked game reads no clock either.

- **Symptom:** none, on any of the six surfaces below, until somebody plays it.
- **Diagnosis, and it is cheap.** Hatari prints `CPU=$pc, VBL=n, FrameCycles=m` on every debugger
  ENTRY, and a breakpoint whose action file is nothing but `cont` costs the emulated machine no
  cycles. So two repeating `:quiet` breakpoints — the frame loop's head and the buffer flip — turn
  either binary into a timeline of (work, wait) pairs on the emulated clock, with no profiler and no
  sampling. Point them at the SAME two places on both sides and the ratio is a finding.
- **THE NUMBER TO WATCH IS VBLANKS PER FRAME, NOT A FRAME RATE, and it is usually quantised.** A
  game that waits on a vblank-driven flag is released only when that handler clears it (every
  second vertical blank, say), so a frame that overruns by one cycle costs a whole release slot and
  the cadence goes 2, 4, 6 with nothing in between. **A mean is a mixture, and a 10% speedup usually
  buys nothing at all.** Judge a histogram; and before taking any lever, work out how many cycles the
  next bucket actually needs.
- **THAT ARITHMETIC IS A REASON NOT TO EXPECT A BUCKET, NOT A REASON NOT TO LOOK.** Levers that do
  not move the mode still move the MIXTURE (more frames in the fast bucket) and often shrink the
  binary. Two worth checking early: a seam door that costs hundreds of cycles around a 24-cycle
  store, and a fixed-trip loop over a hardware register block that pays its address arithmetic every
  iteration. Measure the shim before you assume it is small, and measure it again after: "it is not
  the shim" is a conclusion with a date on it.
- **Where the cycles are is not where a C programmer expects.** Hatari's own CPU profiler over a
  fixed window, with symbols from the linked ELF on one side and from `names.txt` on the other,
  gives a per-routine ratio. Bulk copies land near 2x because `move.l (a0)+,(a1)+ / cmp / bne` is 9
  cycles a byte where a 12-register `movem.l` pair is 4.4; the 4x-plus rows are per-entity loops where
  the original keeps state in registers and the reconstruction spells every read and write through
  the image accessors.
- **A CROSS-UNIT SEAM DOOR IS THE SHIM'S OWN 4x ROW, and it is invisible until you profile by
  symbol.** The kit's `hw_write8/16/32`, `hw_bset8/bclr8/and8`, `hw_read8`, `hw_read16` and
  `psg_port_write` are declared in kit headers and defined in the project's target file, so every call
  from a core is a cross-translation-unit call: the argument pushes, the address widened to its 24-bit
  bus form at run time, a chain of compares classifying the store for the on-target counters, and an
  `rts` — around a `move.l` that costs 24. Every call site passes a CONSTANT address, so ALL of that
  folds if the body is visible: define the kit's own names `static inline` in a header that SHADOWS
  the kit's (the seam pattern), and what is left is the store and its counter. Three notes:
  - the shadow cannot `#include_next` the kit's header — those names are declared `extern` and C
    forbids a `static inline` definition of one — so the shadow REPLACES it, and the two halves then
    have nothing tying them together. Add a build gate that the shadow defines exactly the set the
    kit declares, or a door added to the kit later leaves the project compiling against a stale copy.
  - whatever the shadow includes lands in every core, because every core includes the kit header it
    shadows. Keep the project's own cross-unit header OUT of it, and check that with `gcc -MM` over
    the cores rather than by grepping their `#include` lines — a text grep cannot see a shim header
    arriving through a shadow, and will print green while it does.
  - if the shim counts its hardware stores (the on-target replacement for the kit's write ledger),
    those `counter++`s are now at every call site. They are only interrupt-safe while each is a single
    read-modify-write instruction, so scan the linked disassembly for a plain `move` whose destination
    is a counter rather than trusting one reading of one object.
- **A FIXED-TRIP LOOP OVER A HARDWARE REGISTER BLOCK IS WORTH `-funroll-loops`, per file.** A palette
  upload of eight longwords into `$ff8240` at `-O2` keeps the loop, so each store re-derives its bus
  address and pays the compare and branch. Unrolled it becomes eight `move.l <image>,$ff824x` with the
  addresses as immediates — a fraction of the cycles, and closer to the `movem.l` the original uses.
  Apply it to the ONE file whose generated code you read, assert the file is still one the build
  compiles, and re-run the class-6 addressing scan: unrolling changes addressing modes, which is
  exactly what that scan is for.
- **Two profiler gotchas that make the report lie.** Symbols must be loaded (with `symbols autoload
  off` first) BEFORE `profile on`, which sizes the callsite buffer. And **profiling stops on every
  debugger entry** — so the window cannot count its own frames, and any breakpoint that drives the
  run (a fire-button poke, a state poll) cuts the window short without saying so. Count the window's
  frames from a call the report itself carries — one the program makes exactly once a frame — or a
  cycles-per-frame figure divided by the window's VBLANKS will be off by however much of the window
  the profiler was actually off for.
- **Fix:** there may not be a cheap one, and saying so with the arithmetic is the deliverable. What
  there IS is a surface: put the histogram in the program's own record and check it, so the gap
  stops being an impression and a REGRESSION reddens a run. Set the ceiling from what the tree
  measures today (not from the original, or the check is red on every run and nobody reads it), and
  prove it can go red with a deliberate busy-wait — **gated to the phase the check measures**, or an
  ungated one slows the boot so much the run never reaches a frame and the wrong check fails.
- **And do not scope the fix off the first row you find**: **Sizing the gap in class 13** below. When
  the answer turns out to be "the compiled C costs three times the routine it replaced", **The asm
  twin** after it is the method that collects it.

## Sizing the gap in class 13 — the ways a cost instrument lies

Class 13 is about a gap no surface reports. *Sizing* it is a second problem: each instrument below
can name a prize that is not there while being a careful measurement, honestly taken, over the wrong
span. The positive method at the foot of this section is what to run before any of them.

**1. A profiler row that contains a BUSY-WAIT measures the wait.** Hatari charges spin cycles to the
function they occur in, so a frame stage holding the frame's synchronisation spins reports a huge
"self" cost. Measured on the oracle instead — where the harness releases each wait on its first poll,
so what is counted is work — the same span can cost an order of magnitude less. Before scoping
anything from such a row, put the wait outside the span or take the reading somewhere a schedule
releases it.

**2. An INCLUSIVE row is not a prize either. Subtract the children — ALL of them, by measurement,
not the ones you happen to have rows for.** An inclusive row minus a *partial* child list can leave a
"remainder" that is really the omitted children, and a faithful transcription of the rest then buys
nothing. **Twin the smallest candidate first and take the A/B before committing to the rest.**

**And take the A/B on ONE tree, built twice.** Not a before-and-after across two sessions, where the
window and the workload both move: the same tree with the call-site wrappers as the only difference.
A difference of a dozen cycles on hundreds of thousands is a NO-OP, and only that shape of
measurement can say so.

**2b. The counter-case: a remainder is not small because the children were large.** A stage whose
biggest child is already twinned can still hide most of the gap in its own loops and call glue (an
inner all-pairs walk spelt as a many-argument call where the original has six instructions and a
`bsr`). Subtracting the children is right. *Assuming* the remainder is small because they were big is
a different thing, and it is wrong. Measure the remainder.

**3. Two windows with different PHASE MIXTURES invent a ratio.** A routine called far more often on
one side, at a far higher cost per call, can be exactly one call per frame on both sides once measured
per phase — the window having been nearly all attract on one side and nearly all gameplay on the
other. Re-measure with a breakpoint on the call site, over the same frames asked of both sides, split
by phase. **Say which phase every cross-binary number came from, and either make the two windows the
same mixture or split them.**

**3b. A wrapper's cost is its row MINUS its body's, and only the subtraction is a lever.** An
interrupt entry, a trampoline or a seam stub shows up carrying everything it called, and the
question a fix has to answer is what is left when the callee is netted out — often a few hundred
cycles, a fraction of a percent of the frame. It is the same subtraction as trap 2, one level down,
and it is the one that says when to stop.

**4. "The emulator died" beside a loaded host is not a verdict.** A smoke mode reporting
`Hatari died (status 0)` while other emulator runs share the machine is the emulator losing its race
with the host, not the program failing: **re-run the mode alone before recording anything**. A
headless instrument shares the host with whatever else is running, so a reading taken under concurrent
load is not a reading — for every timing number on this page, and for a suite's wall clock too.

### What worked: the heavy-frame contract table

A complaint like "**it slows down when there are a lot of sprites**" is a claim about the tail of a
distribution, and every instrument that averages (a window, N frames, a mean) averages that tail away.
**An average over frames is the wrong instrument for a complaint about frames.**

What answers it is a contract table taken **before any optimisation**:

1. **Stage one frame the game itself produced.** Walk the *oracle* playing a real section frame by
   frame, record each frame's entity load, and save the busiest image it sees (and a light one for
   contrast).
2. **Price both sides on THAT image, through one instrument** — the original's own machine code and
   the cross-compiled port's linked ELF, both under the same CPU core, per stage and per routine.
   One image, one instrument: no window, no mixture and no average.
3. **Compare against the release slot, not against a frame rate.** Class 13's quantisation rule
   applies: what matters is how much of the slot the frame's work fills. Such a table shows whether
   the excess scales with entity count (the complaint, measured) and how far the busy frame misses
   its slot, which a mean-based table can wildly overstate.

Four things such a table has to get right:

- **Skip a stage the frame's own gates skip**, or its cost is folded into both totals.
- **Price what the game CALLS, not the glue.** A substituted routine is swapped at its *call site*,
  so the harness glue still names the C, and an A/B after a twin lands can report no change because it
  still prices the C. Resolve the shipped symbol out of the linked ELF, fall back to the glue, and mark
  each row with which one it priced.
- **Two clocks, and never unify them.** Musashi counts the 68000's own cycles against no video clock
  — the honest denominator is the nominal 8 MHz second, 160,000 a vblank — while Hatari counts the
  PAL video frame, 512 x 313 = **160,256**, which is what a Hatari reading has to be divided by. They
  differ by 0.16%; calling them one constant would make a Musashi figure claim a precision about the
  ST's video clock that it does not have.
- **State the emulator residual.** These are one core's cycles. Hatari's model carries the ST's bus
  contention and reads the same transcribed code a few percent slower than Musashi does, so every
  margin is thinner on iron. The *direction* is instrument-independent; the headroom is not.

And the coda: **a performance campaign closes on the instrument it owned, not on the truth.** A
verdict from a mean can be arithmetically right and substantively wrong, because a mean cannot see a
cost that scales with what is on screen. Before declaring one closed, price the work on the busiest
state the game itself produces.

## The splice — the port's C inside the original's own program

A full build needs every subsystem it runs reconstructed first. Before that, the verified functions
can still run on the target: keep the ORIGINAL `.PRG` and splice the C into it (FMP's
`projects/fmp/recreate/atari/splice/` is the worked example). The result is a drop-in for the
original file, playable from day one, which moves to C one verified function at a time.

- **Where the code goes.** TEXT cannot grow without moving DATA, which breaks every `n(a4)` of a
  small-model program. Append to DATA instead. First check where the program's memory really ends: a C
  program's globals often run past its declared BSS into the bytes crt0 keeps for the stack (measure
  it over every `n(a4)` in TEXT, excluding asm routines that use a4 as a plain register). Grow DATA
  over them as zeros, and put the code after them.
- **Entering it.** Overwrite each replaced function's first six bytes with `jmp (xxx).l` plus a fixup.
  Check that no original fixup lies under those bytes.
- **Addresses.** Compile the cores with `image` = 0, so every runtime pointer is already real. Make each
  constant program address a reference to a symbol the linker script puts at 0 (the project's address
  macro, FMP's `FMP_ADDR`), and link at the code's Ghidra address with `ld -q`. Every absolute longword
  is then a Ghidra address with an `R_68K_32` beside it, exactly like the original's own pointers, so
  it becomes a GEMDOS fixup (file value = address - load base). A constant written without the macro
  gets no relocation and no error.
- **Calling convention.** A 16-bit-int compiler of the era passes word arguments in 2 stack bytes; GCC
  passes 4. Generated stubs widen them. Read the original's scratch set before trusting GCC's: a
  compiler that keeps d3-d7/a2-a5 and treats d2 as scratch is safe under GCC, which keeps d2-d7;
  check the original's own functions for the register they clobber.
- **Verifying it.** Run the spliced and the original program on the oracle core, entering at the
  original addresses with the same inputs. Load both at a base OTHER than the Ghidra base, or a missed
  relocation is correct by coincidence. Seed and compare the callee-saved registers, or a stub that
  clobbers a4 passes. Then boot it on the target. For a copy-protected game, run the program from a GEMDOS
  drive `C:\AUTO\` with the original disk image still in A:, because protection that drives the FDC
  reads drive A: whatever drive the program came from. Breakpoints on the stubs prove the C ran.

## The asm twin — the original's own instructions inside the port

When class 13's answer is "the compiled C costs three times the routine it replaced", the fast
version is already written: the original's own instruction sequence. A **twin** is a hand-written
transcription of it for one routine, carrying the C signature of the verified core it stands in for.
The target build links the twin; the host differential build never sees it (`tools/recreate_kit/asm_twin.py`).

**Transcription, not optimisation, and that is the whole warrant.** The C core is already proven
byte-for-byte equal to the original, so the fast version is not something to invent. A faithful
transcription is **1.00x by construction** (the excess being the C-ABI prologue the original does not
have). The corollary matters as much — **do not improve on the original**, because a cleverer
instruction is a divergence in a file whose entire warrant is that it does not diverge.

**The C stays the reference, and the twin is differentially verified against it.** The chain is
`original ==(the C's own battery)== C core ==(the twin's battery)== asm twin`, both links byte-exact
over the whole image, so a twin is pinned to the original transitively and neither link is
re-derived. Five checks judge one and a new twin needs all five: the image differential, a
transcription pin (bytes where they are available, otherwise every original instruction address
appearing exactly once in ascending order), a cost pin, a **register check**, and a **build gate**.

The last two are the ones a first twin gets wrong. **The register check exists because the other
three cannot see a clobbered callee-saved register at all**: drop one register from both of a twin's
`movem` lists and correct the frame size to match, and the image is identical, the return value is
identical, the stack balances and the cost pin gets *cheaper*, while on the machine the twin returns
with its caller's register trashed. Seed every callee-saved register with a distinctive constant on
entry and require each one back **by name**; reserving one as an image base does not exempt it
(`tools/recreate_kit/TRAP_MODEL.md`, "The callee-saved file, and the twin defect nothing else could
see"). And the **build gate** exists because the substitution fails *silently*: drop the seam define
and every call site resolves to the C again, which still computes the right answer, three times
slower, with nothing but the frame rate to say so. Ask the objects, not the source — but know the
gate's own blind spot, which is the **intra-file call**: a link-level gate sees undefined references,
so a caller that reaches a twinned core *inside its own translation unit* stays invisible.

**Set the cost bar in CYCLES, from your own measurement, per band.** A flat percentage bar pins
nothing: a shared ceiling can pass a regression of dozens of cycles. Per-twin bars a handful of cycles
over the measurement are what make one extra register in a `movem` (16 cycles round trip) redden them.
Note the scale dependence: a long blit's fixed ABI cost is a fraction of one percent and the same
fixed cost on a short routine is 10%, so a bar quoted in percent is wrong by whichever routine it was
not written for.

**Byte identity is available only over some stretches, and it is worth laying registers out to get
one.** Two things take it away. The assembler re-spells the immediate-to-Dn forms the original's
assembler used (`and.w #imm,Dn` becomes ANDI, likewise CMP/ADD/SUB) — same length, same cycles, a
different opcode word — so a clip prologue can never be byte-equal however faithfully it is copied,
while a row loop usually carries none of those and is. And a position-independent reconstruction
reaches its globals base-relative where the original reads them absolutely, so a routine that
mentions a global on nearly every line can pin nearly nothing. **Pin the spans that can be pinned,
name the limitation, and say what stands in its place** rather than dropping the check. Choosing
which register to reserve for the image base *by which span it leaves pinnable*, rather than by
convention, can make whole runs byte-identical to the original's machine code.

**A twin that CALLS needs a door, and the door constrains what its cost pin may claim.** Off target
the verified cores are host code inside the candidate library, so a `bsr` to one does not link — and
cross-compiling them into the blob would not help, because some of them sit on seams the harness
models host-side. The kit's answer is a **callback door** — unrelated to class 13's cross-unit seam
door — where a stub jumps into a reserved address band, the runner services the callback by calling
the host C with the registers marshalled, and resumes the blob. It is off-target only, so on target
the same `jsr` names the real core and the body is identical in both builds.
`tools/recreate_kit/TRAP_MODEL.md`, "The callback door", is the contract; three of its rules
generalise:

- **An unregistered slot is a REFUSAL, never a zero.** A fabricated result is one both sides then
  agree with.
- **The door destroys the caller-saved file and the condition codes on return**, exactly as a real
  core may, so a stub that forgot to save something fails loudly instead of being carried by a
  courtesy. **One flag has to be a SCHEDULE rather than rubble**: a stub that marshals the 68000's X
  across the call and drops its write-back would be handed the same value a constant poison leaves,
  so the kit alternates X per callback and exports the schedule for a case to pin
  (`TRAP_MODEL.md`, "The marshalling contract"). If such a mutation still survives, check whether a
  case can reach the consumer at all (a flag-destroying door call between producer and consumer
  erases the question) before blaming the poison.
- **The door charges the emulated machine nothing for the C body**, so an off-target cost reading over
  a span containing a call is not comparable to the original's. Pin cost over **call-free spans**, or
  state the number as *the twin's own instructions only*. It is also why a non-leaf twin's bands can
  read *below* 1.00x — which is not a win; it is the callee's absence.

**A TARGET-ONLY ARM IS RUN BY NOTHING OFF TARGET, so count those instructions and say so.** Where a
twin's seam splits by build — the target assembling the original's real spin or hardware write where
the host build goes through the harness — the transcription pin reads the file's text and so sees the
arm's *presence and order*, but nothing checks its **operands**. A wrong polled byte, scancode,
register or bit number passes every off-target check and appears on iron as a hang or a dead keyboard,
which names nothing. Record each such instruction as a row and treat the on-target smoke as the twin's
last check, not an optional one. Watch for privileged instructions there too: `move.w %sr` is
**privileged on the 68010 and later**, so a twin using it in user mode runs on a stock ST and traps on
an accelerated machine (`roxl.l #1` recovers the X flag unprivileged and is cheaper).

**Two cheaper shapes worth knowing.** A routine with several `rts`s is *called* by the wrapper rather
than branched into: the `bsr` costs 18 cycles and every rejection path and row loop stays
byte-identical, where rewriting each `rts` into a branch to a shared epilogue would change the body's
byte layout and put every branch displacement after them out of step with the original's. And a
callee that lives in the same assembled blob is reached by the original's own `bsr` — 18 cycles, no
marshalling — instead of through a door or a C call.

**A twin with no measured gain is still worth building — as a declared VERIFICATION-ONLY twin that
does not ship.** It is what *measured* the slice, so the number can be re-taken rather than
re-argued — but the target build calls the C, the header marks it, and the build gate carries the
marker as a declared category that inverts its usual arm (a marked twin must be defined by an asm
object and must **not** be referenced by a core object). Declaring it in the gate is what stops the
next reader assuming it ships.

**The hard wall: a routine that dispatches through a table of the ORIGINAL's code addresses held in
the image cannot be twinned.** The shape is `lea <table>.l,a0 / movea.l 0(a0,d1.l),a0 / jsr (a0)`,
and what that table holds is the original binary's own handler addresses. A reconstruction is
position-independent code at its own link addresses and the image is data, so transcribing `jsr (a0)`
faithfully would jump into the loaded original and execute its machine code against its own absolute
addressing. Every such dispatcher therefore needs a lookup the original does not have — which the C
already spells — and a twin is measured against the lookup's cost, not against `jsr (a0)`. **Check
for an indirect `jsr`/`jmp` through image data BEFORE scoping a twin.** It makes such a tier's excess a
**dispatch problem, not a transcription problem**: the legitimate fix is a faster dispatch in the C —
a change to a translation that was always ours — which is a decision with its own differential and its
own mutation sweep.

**IF THE TWIN'S OFF-IMAGE EFFECT IS ONE THE ORACLE ALREADY MODELS, IT NEEDS NO DOOR AND NO SECOND
SPELLING.** The door above exists for a twin that calls a HOST core; a twin that drives modelled
HARDWARE is a different case and a happier one. The kit's oracle decodes the YM2149's two ports in
its own memory callback (`m68k_write_memory_8`), and `run_bench` shares those callbacks — so a twin
that writes `$ffff8800`/`$ffff8802` with the original's own bare `move.b` pairs leaves its register
writes in the ORACLE's ordered PSG ledger, while the C core it is compared against leaves the same
writes in the CANDIDATE's (`src/psg.c`). Comparing the two streams beside the image is then the whole
differential, the `.S` carries no `#ifdef` at all, and **what the differential runs is
instruction-for-instruction what the machine runs**. The mutation that proves the surface is live is
changing the data port from 2 to 3, which leaves the image byte-identical and reddens the ledger
alone. Check what your oracle already decodes before reaching for a door — every seam you do not open
is a seam that cannot drift.

**AND THE `.S` IS ASSEMBLED TWICE, SO PIN THE OBJECT THAT SHIPS, not only the blob that is tested.**
The host differential assembles it with the kit's flags and the target build with its own. Nothing
holds the two outputs together: a twin that grew an `#ifdef` — the callback door, a build-mode
guard — would be verified in one form and shipped in another with the transcription pin green over
the wrong one. The fix belongs in the target build: objcopy the object about to be LINKED, slice it
between the same `<name>_body` / `<name>_body_end` labels the test uses, and compare it against the
same original bytes. The same gate catches the cheaper mistake of the two builds diverging by
accident — a `-D` that changes an `.equ`, an include path that resolves differently.

**A TRANSCRIPTION PIN BRACKETS THE TRANSCRIBED SPAN, AND THE PROLOGUE IS OUTSIDE IT.** Say so
wherever the prologue's properties are relied on. An interrupt entry that pops the image base back
off the stack rather than re-reading it is legal only because the hand-written callee treats its
incoming argument slot as read-only, which m68k SysV does not require of a callee and GCC does not
do — and the byte pin does not cover those instructions. The surface that does is a few lines of test:
outside the bracket, the stack pointer may be named exactly N times and the argument load must be one
of them. Match `%a7` as well as `%sp`; they are one register, and a scan for one spelling is a scan a
future edit walks past. **Read those lines out of the assembled OBJECT rather than out of the `.S`'s
text** — the moment the file has two arms behind a build flag, a text scan reads both and can be
satisfied by the one this build did not assemble.

**AND WHEN THE TWINNED ROUTINE IS AN INTERRUPT HANDLER, THE CHEAPEST PROLOGUE IS THE VECTOR ITSELF.**
The usual shape puts the port's vector glue in the shim — save the caller-saved half, push the image
base, `jsr` the twin (which saves the callee-saved half and reads the base back off the stack), pop
it, do the hardware mirror, restore, chain — and pays for two register saves, an argument pushed and
popped, and a call/return pair on top of a body that is already the original's. Fold the vector INTO
the `.S` as a second entry behind the host/target flag: the two arms are mutually exclusive, the
target's falls THROUGH into the transcribed body, and one epilogue serves both if the vector pushes
its chain address BEFORE saving any register, so that the closing `rts` is one instruction either way.
**Know what the seam costs before taking it**: `kit.mk` says of `RECREATE_HOST_DIFFERENTIAL` that what
may hang off it is "the one instruction that stands in for a link, and nothing else", and this hangs a
whole entry and epilogue there — so the fold widens that contract and has to pay for the widening.
Guarding the target arm on a project `-D` instead is not the way out: a `.S` is a core, and a core
that reads a target-only macro is what the containment gate exists to refuse. The `.S` now holds an
arm no differential runs, so it needs a gate of its own over the LINKED disassembly — the routine from
its label to its one `rts`. **Write those checks as DERIVATIONS, not as literals, and pin ORDER as
well as presence**: `jsr|bsr|jmp` is not a branch, so scrape the PROLOGUE separately and refuse any
control transfer in it; assert the last line IS the `rts` and that the only labels inside are the
routine's own (or an `rte` epilogue moves every check into the neighbouring routine); read both
`movem` lists out of the disassembly, hold them equal, and require every register the routine
MENTIONS to be in them; and derive the hardware store's base register from the prologue's own load
and assert its line precedes the restore (mirrored after the `movem`, it stores the interrupted code's
register). The profiler's accounting changes too: a `jsr`ed tick's cycles come out of whatever it
interrupted and into a row of its own, where an autovectored handler leaves them in — so folding the
vector makes the per-function rows comparable with the original's, and every comparison taken before
it incomparable with the ones taken after.

## Fitting the machine — measuring a memory budget instead of assuming one

A reconstruction is a GEMDOS program *inside* a TPA where the original often *was* the machine's
memory, so "it ran on a 512 KB ST" says nothing about what the port needs. A port that carries the
harness's full 1 MiB image as `.bss` needs a 4 MB machine until the budget is measured. The method:

- **Take the budget from the basepage GEMDOS handed you, not from a spec sheet.** Latch the basepage
  and the entry stack pointer in `_start` *before* any `Super(0)` moves the stack, and publish them
  in the program's own record. The **floor** is `p_bbase + p_blen`, not the top of your image — a
  `.bss` object linked after it sits above it — and the **ceiling** is the *lower* of `p_hitpa` and
  the SP you were entered with, because a launcher that pushed an environment breaks the convention
  that they are equal. Charge the 256-byte basepage to the bill: GEMDOS carves it out of the same TPA.
- **Measure the worse medium and pin the measurement.** A floppy boot and a GEMDOS drive leave
  different TPAs; take the smaller as the conservative figure, and re-take the pinned constant on
  every run against the machine in front of it, so a TOS build or an AUTO-folder resident that ate
  low memory reds there instead of leaving the size gate quietly too generous.
- **An address census, and it must fail closed**: a check that cannot run must fail, not pass. If you
  shrink the target's image bound, the claim is that no address the game can produce lands in the gap.
  Enumerate every absolute the cores can name — in **every spelling**: the headers' `#define`s *and*
  the `.equ`s any linked asm restates, which a header grep would miss — and have the build re-run the
  census rather than trusting a number somebody checked once.
- **Watch the bands a census cannot cover, and there are two of them.** A census names bases; it
  cannot cover an address the code *computes* (a blit one row past the buffer) or the extent of a
  named one. So: a **tail** band inside the image above everything named, checked for **zero** —
  because zero is what both shores hold there and a pattern would make the target build differ from
  the differential — and a **guard** band outside it, filled with a **pattern**, because zero is also
  what a `memset` overrun leaves. Mutation-test both arms, and place the bands where the one-row
  overrun they exist for would land.
- **A LOAD ADDRESS IS A BUDGET WITH TWO ENDS, and only one of them is the one you set.** The size
  gate above bounds the program from below; a game that builds its own buffers **downwards** from
  `Physbase` bounds it from above, and the two close on each other. So the target's boot harness
  asserts a MAXIMUM LOAD ADDRESS per boot, beside the size it already asserts — one number, checked
  where the machine actually put the program. Assert it every run: the headroom is small enough to be
  spent by a different TOS, a resident, or a `.PRG` that grew. Missing it looks like one correct
  screen, then an illegal instruction — exactly like a missing deprotection patch.
- **Say what the shrink left unpinned.** The kit's image-bounds helper (`os_in_image`,
  `tools/recreate_kit/include/os.h`) stops at a different address on each shore, so two guards in
  verified code fail at different points off target and on. Both fail by *not writing*, the census
  argument holds them, and pinning it would mean adding a refusal counter to verified code — so it is
  recorded as unpinned rather than argued away.

## The observable surfaces

An on-target run can be watched on exactly six surfaces, and no more. They are listed here because
the useful question about any on-target change is not "is it right?" but **"which of these six would
have shown me if it were wrong?"**

| surface | what it is | what it cannot see |
|---|---|---|
| **memory** | framebuffers and image bytes, dumped by the program or by `savebin` | anything that never lands in RAM: the shifter, the PSG, the IKBD, TOS's own variables |
| **the trap ledger** | which OS calls were made, with what arguments (Hatari `--trace xbios,gemdos`) | what the *device* did with them |
| **the hardware-state vector** | the registers themselves, read back at a frame anchor — shifter pens, resolution, YM file, video base | the ORDER things reached them, and anything between two anchors. **And any register whose value is a PHASE rather than a state**: if the game has music playing at the anchor, the PSG's sound registers depend on which vblank the boot finished on, and two boots of the *same binary* disagree about them. Measure that before comparing them (boot the original twice and diff the vectors); what moves is not evidence, and the surface that can compare it is the timeline below |
| **rendered pixels** | Hatari `screenshot`, i.e. the emulator's real video path | nothing about *why*; and it is only as reproducible as the emulator's frame rendering |
| **timelines** | the ordered stream of hardware writes (`--trace video_color,psg_write`), reduced to a per-phase shape — **and the run's own PACING**: vertical blanks per frame, interrupt service rates, taken from the program's record or from a repeating `:quiet` breakpoint's `VBL=`/`FrameCycles=` lines (taxonomy 13) | values it does not sample; it is a shape, not a state. Pacing measured on the host's clock rather than the machine's is worth nothing at all |
| **exit status and the log** | the emulator's own return code plus its bus/address-error and halt lines | anything the machine survives *and* does not log |

**A gotcha that makes one of these surfaces lie, and it is the emulator's rather than the machine's.**
Hatari 2.6.1 exits on `--run-vbls` **without writing a modified `.ST` floppy image back to the host
file**: the GEMDOS trace shows the `Fcreate`/`Fwrite` pairs and the FDC trace the write-sector
commands, while the image's sha256 never changes — the sectors reached the emulated disk and stopped
there. Quitting from the **debugger** does flush it, because that path ejects both drives, so a check
that needs the bytes must end on a breakpoint whose action is `quit` and keep `--run-vbls` as the
backstop for a machine that hangs first. The corollary bites the other way too — **a debugger quit
will flush a disk a pass did not mean to modify**, so a pass that claims a volume was left alone
should assert its digest rather than trust the trap ledger.

**One class these six used to be the ONLY answer for is now the differential's.** A store to a
memory-mapped I/O register — the shifter's colour row and screen base, the MFP's in-service
registers, the ACIA's data port — lands outside the 1 MiB image, so without a hardware WRITE ledger a
reconstruction that made none of a routine's hardware stores would be byte-for-byte identical to one
that made every one. `harness.differential` compares both sides' ordered `(address, width, value)`
store stream for every case (`tools/recreate_kit/TRAP_MODEL.md`, "Phase 10"), so a missing, extra,
reordered, mis-addressed or wrong-width store is an ordinary red off target.

**AND A READ-MODIFY-WRITE MUST NOT BE SPELT AS A STORE.** `bset #6,$fffa09`, `bclr #0,$fffa0f` and
`andi.b #$fc,$ff8260` store a FUNCTION of the byte the register already held, at addresses the seeded
read model does not name — so off target the read answers a fabricated `0`. A reconstruction that
computed the value from that `0` and called `hw_write8` would pass the ledger (both sides compute from
the same `0`) and be wrong the moment it was cross-compiled: on the machine the store lands for real
and clears every bit the instruction should have preserved. The kit's `hw_bset8`/`hw_bclr8`/`hw_and8`
(`include/hw.h`) are what a reconstruction calls instead — off target they ledger exactly the byte the
oracle's own instruction produced, so nothing about the differential changes, and on target the build
supplies the real instruction. **No off-target surface separates the two spellings** — the kit's own
`test_the_operations_are_indistinguishable_off_target_from_the_defect_they_retire` is a GREEN case
that measures precisely that, which is why the operation has to be spelt rather than inferred.

What the ledger still cannot hold is the OPERAND of the two that produce `0` from `0`: a `bclr`'s
`0 & ~bit` and an `andi.b`'s `0 & mask` are `0` whatever the bit or the mask, so those stay this
page's business — the **hardware-state vector** is their surface. (A `bset`'s bit IS held: its value
is `0 | (1 << bit)`.)

**The rule: every on-target change names the surface that would catch its failure. If it names none,
that is the finding** — not a reason to proceed carefully. Add the surface, or record in `STATUS.md`
that the change is unpinned and why. Each surface has a defect only it sees:

- **The EA pen shift** (class 6): every memory check green, every pen one register high → the
  **hardware-state vector**.
- **A palette re-armed every vblank**: hundreds of loads where the original makes a handful, all
  writing the same correct words, so every snapshot is green → **timelines** (a wrong route to the
  right state is invisible to every snapshot).
- **Video-base truncation** (class 8): framebuffer, pens and dumps byte-identical, bitplanes permuted
  on screen → **rendered pixels**, plus the `Physbase` read-back.
- **A half-blind exit detector**: Hatari writes its log to *stderr*; a parser reading *stdout* scans an
  empty string while the return code still works → **exit status and the log**, and the lesson that a
  surface can be present and vacuous.

**A "we left the machine as we found it" check must subtract a CONTROL boot.** Comparing the video
registers, `_v_bas_ad`, `nvbls`, `conterm` and the `_vblqueue` slots before and after your program
measures *the operating system* unless the same comparison is run over a boot with **no program at
all**: EmuTOS by itself moves palette pen 7 from `0555` to `0ddd` and installs its own routine in
`_vblqueue` slot 0 on the way to the desktop, so a teardown check without the control has a built-in
red it will be tempted to whitelist. The same subtraction is what makes any before/after machine-state
surface mean your change.

The practical form of the rule for the writes a shim makes: **read every one of them back.** A write
to RAM (TOS variables, KBDVBASE, a VBL queue) reads back exactly; a write to a write-only device (the
IKBD) gets the strongest available proxy — the next reply arriving, the transmitter draining — and
the residual blindness gets written down next to it rather than assumed away. Record *which checks
ran* as well as *which failed*: a check that silently stops running looks identical to a passing one.

## Diagnostic toolkit

You cannot single-step a `.PRG` the way you diff a function. These techniques turn "it's wrong on
hardware" into a localised answer.

- **Run the original binary as the benchmark.** Stage the *original* `.PRG` + its data on a Hatari
  drive and run it exactly as you run yours (same TOS, `--memsize`, `--joy1 keys`). It is the ground
  truth for speed *and* behaviour: "the original's menu is snappy, ours is slow" turns an "is this
  inherent?" debate into "this is a regression, find it." TOS boot-time bus errors at `PC=$e000xx`
  are the ROM probing hardware — harmless, ignore them; a panic from *your* text segment is real.

- **On EmuTOS, an `AUTO` folder on the GEMDOS drive hijacks `--auto`.** EmuTOS scans it before
  `--auto` can run anything, so staging a game and a benchmark in one host directory means every
  `--auto C:\BENCH.PRG` silently runs the *game* — which never terminates, and looks from outside
  exactly like a hang. Keep the emulator's GEMDOS drive free of `AUTO` and stage the bootable-floppy
  layout in a directory of its own. **This contradicts the floppy bullet below**, which says a GEMDOS
  drive gets "no desktop AUTO scan": that holds for the TOS ROMs, and EmuTOS is the exception — so a
  staging layout that works under one ROM is not evidence about the other, and the check to run is
  which binary actually started.

- **Border/background-colour probe.** Write palette reg 0 (`$ffff8240`) to a distinct colour at
  points of interest; the screen colour tells you which branch ran with no debugger (red when the
  joystick state had bits, green when the console returned a key, blue idle isolates a dead input
  path). Write **one** register with a constant — `*(volatile uint16_t *)0xffff8240ul = 0x700;` — and
  never a loop over several of them: `$ffff8260`, four registers past the end of the palette, is the
  resolution register, and taxonomy class 6 is what a loop that runs one register long does to the
  machine. A probe is throwaway code, which is exactly why it gets written without thinking.

- **A capture is not a surface.** Hatari writes a PNG whether or not the machine is doing anything,
  and exits 0 after a bus error it only mentioned in its log, so "all the screenshots exist" is not a
  result — it is the same vacuous check as the half-blind exit detector above, wearing a picture.
  A headless capture run passes only when four things hold: the emulator's **return code** is clean,
  its **log** carries none of `Bus error` / `Address error` / `CPU halted` / `Failed to load` (never
  a generic `/error/i` — Hatari prints `ERROR: symbol table missing from the program!` for every
  stripped `.PRG`), every capture holds **more than one distinct colour** (one colour is a photograph
  of a blank screen), and the late captures are **not the same picture** as the first (equal frames
  mean the run never left where it started). A blank frame is worth RETAKING before it is worth
  failing on — programs blank the screen between pages, and where that gap falls moves with the TOS
  version — but a screen still blank after every retry is the fault, so the check stays. And anchor
  the timeline on things the MACHINE did rather than on a stopwatch: the program's own arrival in RAM
  (poll a dump for its relocation-free signature) to start it, and a breakpoint's own report to date
  anything after a gate. A fixed delay lands wherever the host's speed and the medium put it, and the
  picture cannot tell you it landed wrong. `tools/hatari_headless.py` is where this repository keeps
  all of it.

- **Booting from a FLOPPY image instead of a GEMDOS drive — three things that bite.** A GEMDOS
  drive (`--harddrive DIR --auto C:\X.PRG`) is a host directory: no FAT12, no FDC, no TOS floppy
  driver, and no desktop AUTO scan. Moving to `--disk-a IMAGE.ST` puts all four under the program,
  which is what the machine on the desk actually runs — and changes the harness in ways that read
  like crashes if you have not met them.
  1. **`--run-vbls` expiring does NOT write the image back; quitting does.** Hatari holds the volume
     in memory and flushes it when the emulator shuts down properly: a run left to hit its vblank
     budget leaves the host file byte-identical (the program's output files simply are not there),
     and the same run closed through the command FIFO has them. So a driver must WAIT for the machine
     to finish and then CLOSE, and the thing it waits on has to be visible during the run — the
     `--trace gemdos` ledger showing the file created, written **and closed** (the close is where
     GEMDOS flushes the last sectors and the directory entry).
  2. **The program's own files are unreadable while it runs**, for the same reason — which kills the
     "the shim writes its load address to a host file and the driver breakpoints on it" trick. Two
     replacements, in order of preference: the **vector the program installs** (`$70` does not move
     with the TPA, so its contents minus that handler's ELF symbol offset is the load base — one
     4-byte dump per poll), or a **RAM signature search**. The search has a precondition worth
     checking first: it cuts its needle from the bytes BEFORE the program's first relocation, so a
     `.PRG` whose first fixup is a few bytes in cannot be found that way at all.
  3. **Hatari refuses `--machine ste` on TOS <= 1.4 and silently switches back to `st`.** The log
     says so once (`TOS versions <= 1.4 work only in ST mode`) and the run then reports on a machine
     nobody asked about, or hangs waiting for a debugger that never answers. Refuse the combination
     up front from the ROM's own version word (a big-endian word at file offset 2, `$0104` for 1.04).

  What the medium buys is worth the trouble: it is the only configuration in which class 11's
  question about a displaced TOS vertical blank is real, because the displaced handler owns the
  drive's motor timeout and media poll.

- **Byte-compare against the original by dumping its RAM.** The strongest side-by-side there is,
  and it costs one Hatari debugger script. Run the ORIGINAL binary to the screen you want, dump the
  whole machine (`b VBL > N :once :file act.ini` with `savebin dump.bin 0 0x400000` and `cont` in
  it — host paths, not GEMDOS ones, and give Hatari `/dev/null` on stdin or the debugger blocks),
  then **search the dump for your own framebuffer bytes**. A hit means the two bitmaps are equal,
  and you never had to find the original's screen address. Compare BITPLANES, not colour: the
  palette is off-image on both sides, so it is a GUI check instead.

- **Run the original as a DIFFERENTIAL, not just as a benchmark.** The RAM-dump comparison above is
  a single screen; the same debugger turns it into a frame-by-frame equality test against the
  shipped binary, which is the strongest on-target statement a reconstruction can make. The
  techniques that make it work are below; the invariants they serve are stated as one procedure in
  [Making two runs of two binaries comparable](#making-two-runs-of-two-binaries-comparable):
  * **Discover the load base, never assume it.** Search a RAM dump for a signature taken from a
    *relocation-free* part of the `.PRG`; the hit's address minus its file offset is the base. It
    varies with the ROM and with what TOS put below the TPA. Every anchor is then
    `base + (ghidra - load_base)`.
  * **Pin the randomness where the two programs AGREE.** A game whose "RNG" harvests its own text —
    a common trick — reads different bytes in the two loads, because relocated longwords hold
    *file value + load base*. Forcing the same `Random` result pins only the starting offset into two
    different streams. Park the cursor inside the largest **relocation-free** stretch instead, and
    report how far it travelled so the test can prove it never left.
  * **Inject a keystroke ON the trap, not after it.** Forcing `Bconstat` to say "a key is waiting"
    makes the game call `Bconin`, which BLOCKS on an empty buffer and never returns. Break on the
    `trap` instruction itself and set both `D0` and `PC` past it.
  * **Anchor frames on a per-frame routine's entry.** Hatari's `b pc=$x :<count> :once` fires on the
    count-th hit, so one breakpoint per sample frame reads that frame off exactly (a count of `1` is
    rejected — use a plain `:once`). And feed the emulator a stream of `c` on stdin: an action file
    ending in `cont` still drops the debugger at its prompt, and a prompt with nothing to read stops
    the emulation dead after the first breakpoint.
  * **Choose the sample depths by where the screen MOVES.** With neutral input a game can be static
    for most of a window, and a depth whose neighbouring frame is identical cannot detect a
    mis-anchor at all. Measure frame N against N+1 first and sample only where it differs.
  Then **control the control, with a fault you INJECT**: re-run the pinned side deliberately
  mis-anchored by one frame and require the comparison to FAIL. A "sensitivity check" assembled from
  numbers you already hold is a theorem, not a control (comparing `ours[early]` against
  `shipped[late]` is guaranteed to differ once the main compare has passed). Check the dump LENGTHS
  too: `zip`-style comparison stops at the shorter side, so an empty dump reads as a perfect match.
  * **Compare the PALETTE as well as the bitplanes, and read both off the HARDWARE.** A framebuffer
    compare sees plane indices; the colour they resolve to lives in shifter registers that are in
    neither program's image, so a byte-identical framebuffer says nothing about what the screen
    looked like. Dump each side's pens with `savebin <file> $ffff8240 32` at the same frame anchor,
    and mask to the bits the machine implements — on the ST three per gun, because a CPU read returns
    the unused fourth bit as bus noise while the debugger's read of the emulator's model does not.
    Know its limit: it compares the pens AT the anchors, so a pen that is right there and wrong in
    between still passes, which is exactly the shape of a flashing colour.
  * **A shim that PUSHES a palette must push on CHANGE, not per vblank.** The game owns the hardware
    between its own `Setpalette` calls; re-arming `_colorptr` every vblank stamps all sixteen pens
    back over anything its `Setcolor` just did. Pushing on change also makes the two shifter traces
    the same shape, at the cost of one vblank of latency worth stating.
  Finally, **say which pins turned out not to be load-bearing** (a pin whose removal still matches at
  every sampled frame). Reporting that is the difference between evidence and theatre.

- **Hatari's CPU profiler — per-function cycles, on the shipped binary as well as yours.** The
  strongest cost instrument available, because it needs no instrumentation inside either program:
  the ORIGINAL can be measured exactly the way your port is, over a window of the same length, and
  every number then becomes a ratio instead of an emulator's arithmetic. Things about it that each
  cost a session to learn:
  * **Load the symbols BEFORE `profile on`, and `symbols autoload off` before THAT.** Autoloading
    frees and replaces the table on every debugger entry, so a table loaded with it still on is gone
    by the time the window closes; and the profiler's callsite buffer is SIZED at `profile on`, so
    symbols arriving afterwards get no slots and `profile callers` comes back empty.
  * **Pass the load offset as a NUMBER, then pin it.** `symbols <file> $12596` works; `symbols
    <file> TEXT` — the debugger's own variable for the running program's text — is not accepted
    there. Compute the base as above, then check it: `e TEXT` prints the base into the log and must
    equal the offset you placed the symbols with. A WRONG BASE DOES NOT COME BACK EMPTY — Hatari
    resolves a PC to the nearest symbol BELOW it, so every cycle is still attributed, to the wrong
    name, in a report that looks right.
  * **`b VBL > N` cannot open the window.** It fires during TOS's own boot, which can spend thousands
    of vblanks probing an absent floppy before your `.PRG` is loaded at all. Open at a PC and CLOSE
    from inside that breakpoint's action file with the stop-then-shoot idiom `b VBL > VBL :1000`,
    where the hit count IS the number of vblanks later. That action file ends in `q`, not `cont`.
  * **`used cycles` is printed PER MEMORY REGION.** RAM and ROM TOS are separate blocks of one
    `profile stats` dump, so a regex that takes the first match silently drops the OS time — which
    one side of a differential has and the other does not. Sum the regions, and anchor the parse
    after your own `echo` so it cannot read an earlier dump's.
  * **An `= N s` entry can carry no totals at all.** Hatari attaches inclusive/exclusive
    calls/instructions/cycles only to subroutine arrivals it could attribute; the unknown caller at
    the moment profiling was switched on (`0xffffffff = 1 s`) has none. Dividing the charged cycles
    by the number of arrivals then reads low. Take the call count from the EXCLUSIVE totals' first
    field and keep "arrivals" as the separate notion it is (it is what a frame count needs).
  * **A function entered by `bra`/`jmp` gets no totals either**, and its cost is folded into the
    jsr-entered ancestor that reached it (a frame loop often is one), so a per-call table has to
    exclude such functions and say so, rather than print a zero.
  * **Symbol names contain dots.** GCC emits `foo.part.0` clones, and a `\w+` pattern for the callee
    name at the end of a `profile callers` row truncates the entire report at the first one, with no
    error anywhere. Split on the separator, not on a name shape, and keep a completeness guard (rows
    parsed == callee rows in the block).
  * **PROFILING STOPS ON EVERY DEBUGGER ENTRY — hold state with ONE poke in the opening script,
    never a per-frame breakpoint.** Measuring the game with the joystick held means poking the byte
    the input handler writes; re-poking it at every arrival at the frame loop leaves the window with
    ONE frame in it. Put the poke in the window's own opening action file, before `profile on`, and
    rely on the machine to leave it alone: with no real input events nothing rewrites that byte.
  * **AN INTERRUPT HANDLER IS NOT IN THE CALLERS REPORT AT ALL — sum the PER-ADDRESS data instead.**
    An autovector entry is not a subroutine call, so a handler reached from a hardware vector carries
    no totals (a 200 Hz ISR can show a handful of thousands of arrivals charged), which reads as a
    routine that costs nothing rather than one that was never costed. The profiler's per-address
    data has no such notion, so sum the rows inside the handler's own address range, taken as
    [symbol, the next symbol in the map). Three things about getting those rows out of Hatari 2.6:
    - **`profile save <file>` is the command, and the rows come back in the LOG, not in the file.**
      The disassembler prints to stdout whichever stream the profiler hands it, so the saved file
      keeps the section header, the symbol labels and one `[...]` per row while the rows themselves
      land in the debugger's output. A parser pointed at the file reads a well-formed dump of nothing.
    - **`profile addresses` PAGES, like the debugger's `d`.** One call prints a screenful of rows and
      leaves the rest for the next call — a report that looks exactly like a complete one.
    - **Pin the row count.** Hatari prints `Disassembled N (of active M) CPU addresses`; assert that
      your parse read N and that N == M. Rows are `<8 hex> <opcode words> <disassembly> P% (instrs,
      cycles, ...)`, the disassembly carries parentheses of its own (`(a7)`, `($000c,a7)`) so anchor
      on the TRAILING group, and the fields grow i-cache/d-cache columns when cache emulation is on —
      take them by index. The rows are every address the window executed, so their cycles sum to the
      window's own total: an exact second check.
  * **`:trace` prints a match count, not the VBL line; a `cont`-only action file is the per-frame
    clock.** What prints `CPU=$..., VBL=N, FrameCycles=M` is a plain debugger ENTRY, and `:quiet` is
    exactly what suppresses it — so a breakpoint whose action file is nothing but `cont` times every
    arrival for free (`VBL * cycles-per-vblank + FrameCycles` is an absolute cycle count) while
    `:trace` gives you a total at the end of the run and nothing else. That is how to time the frames
    THEMSELVES rather than the window: a breakpoint at the frame loop and one at the buffer flip make
    each frame a WORK span and a WAIT span, and a window average cannot see either (a frame rate a
    little short of full can be every frame at full rate but a few instrumentation frames).

- **Raster colour-bars for timing.** Set the border to a different colour before each per-frame
  stage; the on-screen *height* of each colour band is that stage's share of the frame. A single
  dominant band = the bottleneck. (Caveat: if everything "flashes with no dominant colour," the cost
  is spread — a real result meaning no single hot function, not a failed measurement.)

- **`--cpuclock` bisect (8/16/32 MHz).** Overclock the emulated CPU. If a higher clock makes it
  smooth → the problem is **CPU-bound** (compiled-C tax, chase codegen). If nothing changes → you're
  frame-capped or blocked elsewhere, not compute-bound. Also the shipped workaround for playing
  faster than a real ST.

- **Oracle instruction counter.** The Musashi shim exposes `osh_num_insns()` (Python:
  `emu.run(...)` returns `out_regs["ninsns"]`). Run a function through the oracle with a test's
  realistic staging to get its exact per-call instruction count on the *original* code — objective
  per-function cost, no emulator GUI — and confirm or clear a suspected hot function before you spend
  effort optimising it.

- **Isolate a subsystem with a build flag.** A `-DNOAUDIO`-style define that stubs one subsystem
  (sound, a render stage) tells you by A/B whether it's the culprit — but prefer the raster bars /
  instruction counter first; they answer "which one" in a single run instead of one rebuild each.

- **Coverage-gap report — find the unverified triggers before they ship.** The oracle can track the PCs it
  executes (`osh_cov_*` in `tools/recreate_kit/oracle/shim.c`). Run the differential suite with it on, then list
  every call site to a sound/OS *sink* (`Dosound`, the music and effect starters) that **no test executed**. Those
  are exactly the class-5 triggers — off-image or fuzz-unreached, so the image diff is blind to them. This is the
  systematic answer to "the diff is green but a sound is wrong". No report script is part of this repository.

## Making two runs of two binaries comparable

The toolkit's "Run the original as a DIFFERENTIAL" bullet is the *mechanics*. This is the **contract
underneath** — the six things that must hold before a comparison between the shipped binary and your
`.PRG` means anything, because every one of them, violated, produces a comparison of two different
moments that still prints a number. Build them into a project's own smoke driver as modes (a frame
comparison and its fault variants) rather than as separate tools.

**1. Anchor each side on ITS OWN address — and be ready for one side that cannot have a PC anchor at
all.** Discovering the load base per run is the toolkit's bullet; two hardenings are not.
*Verify the signature hit by RELOCATION*, because during a floppy boot the program's bytes are also
sitting in a disk buffer and a bare search finds two — only the loaded copy satisfies `longword ==
file's longword + base`, which is an exact test rather than a heuristic, and two surviving matches
must be a refusal (`tools/hatari_headless.py`, `locate_by_signature`). Where the needle cannot be cut
at all, fall back to the installed-vector trick the floppy bullet above describes — and confirm *its*
answer by relocation too. On your own side, take the anchor from **the binary's own report of
itself**, never from a build artifact: a per-mode `.PRG` can persist while the ELF is overwritten by
every build, and a stale ELF supplies an anchor a few bytes out on which the mode *goes green on the
wrong breakpoint*.

And a PC anchor can simply lose a race. An original that runs `_start` in a few milliseconds of
emulated time is already past the anchor by the time a RAM poll has seen the program and computed its
base, and the breakpoint never fires. Anchor that side on a **state** rather than a PC — the last
colour register holding the boot palette's last pen, a condition that fires whether it was armed
before or after — with the value read off *the shipped binary's own staged image*, so nothing about
the comparison is circular. A state is a window rather than an instant, so it needs its own
validation: require what only the boot produces (all sixteen pens equal to the boot palette), or a
mis-anchor into a front end shows up as most of the framebuffer apart.

**2. Define a frame as the loop head's own ARRIVAL COUNT, and write the equation on both sides.**
Not wall clock, not vblanks: *one pass of your frame function here is one arrival at the original's
loop head there*, so "frame 60" means the same thing to your counter and to a Hatari breakpoint's hit
count. Sample N is the state AFTER N passes, so the breakpoint is armed for hit N+1 (which is where
the toolkit's rejected-`:1` gotcha bites). The sample list must have exactly one home across the
language boundary (parsed out of the `.c`, or out of the build script) or the two sides compare
different frames under the same name. And **one breakpoint per (PC, hit count)** — a memory-dump set
and a capture set anchored at the same frame disturb each other's counters, and the pictures and the
framebuffers then come from different moments: wrong quietly rather than loudly, so refuse the
collision in the driver.

**3. Inject the input at the WAIT, on both sides, and release it every frame.** Poke the byte the
interrupt handler would have written, at the poll both programs make, then **release it at every
loop-head arrival on both sides**, so every compared frame sees a neutral stick whatever the driver is
doing with the button. That release is what makes the input *identical* rather than merely similar.
Two rules come with it. **Never poke on a wall clock**: it makes the framebuffer differ by a different
number of bytes from run to run, which is a non-deterministic comparison and worth nothing. And **say
what the poke skips** — this is
[taxonomy class 12](#12-a-gate-crossed-by-a-poke-is-a-gate-whose-input-path-never-ran) by construction
on *both* sides, and here it is not a choice: a key bound to Hatari's keyboard-as-joystick emulation
is swallowed headless, so the stick cannot be pressed from outside at all. Where the input is a TOS
console read rather than a joystick, use the toolkit's *"Inject a keystroke ON the trap, not after
it"* form instead.

**4. Separate the phases, pin ONCE at the boundary, then let the state evolve.** The two binaries
reach the frame loop through different front ends of different lengths, so anything compared across
that boundary is sheared by construction. Run both to their first arrival at the loop head, apply the
pins *there* (seed the RNG, zero an entity table), and stop — **no pin is applied per frame, because
the state has to evolve identically from the loop head and re-applying it every frame would hide
exactly the divergence the comparison is for.** Defend a pin rather than assuming it: zeroing a table
is not fabrication when an all-zero table is what a just-booted machine holds. Police the far end
too — refuse any sample at or past the frame where the two random streams part (the first life
lost, say), and measure that frame per build, since it moves when the cores change.

**5. The control is a fault you INJECT, and its classification must be TOTAL.** Mis-anchoring by one
frame and requiring failure is the toolkit's; the shape that scales is a *fault build* per surface (a
corrupted pen, a mis-aligned screen, a per-vblank palette re-arm, one dropped step of a game-state
chain). Two disciplines make them real. **Each fault names EVERY check** as one it must trip or one it
must leave alone, because a lookup defaulting to "pass" would leave a surface added later silently
unasserted and would read a typo'd check name as a pass; and the verdicts stay **per surface, never
OR'd**, or a fault build passes on the boot-time failure it caused while the surface it exists to
exercise is blind. Then **record the controls that did not work** (a fault whose effect is undone by
the end of the frame, before the sampled anchor). *A control that cannot go red says nothing about the
checks it exists for.*

**6. Know what the comparison covers, and name what it cannot.** It covers the framebuffer, the
program's own records and the hardware pens, **at the sampled frames**. It does not cover the ORDER
of anything between two anchors: that is the `timelines` row of
["The observable surfaces"](#the-observable-surfaces), and a snapshot cannot see a wrong route to a
right state — which is precisely what a per-vblank palette re-arm fault demonstrates. Two riders.
**Rebase pointer fields, do not skip them**: a record holding absolute addresses differs between the
two loads for a reason that is not a bug, and converting the shipped side's pointers into your
address space is *stricter* than excluding them, because a sprite pointing at the wrong bank is still
caught. And **a timeline arm is not always available, which is a result rather than a gap to paper
over**: over a window where effects and tunes fall at different absolute times on the two sides, a
timeline goes red on faults that touch no sound at all. *A check that moves for a reason it cannot
name is not one to ship.*

## Verifying an on-target fix without breaking verification

Every fix above touches PRG-only code or a host/target-conditional, so the invariant is: **the
differential suite must stay green and byte-identical.** The workflow:

1. Make the change behind a seam or a `__BYTE_ORDER__` guard so the little-endian `.so` path is
   unchanged.
2. `make` + run the full differential suite — 100% pass, same as before (the harness can't see your
   change, which is the point).
3. Confirm the on-target codegen actually changed (`objdump -d`: shuffle gone / call gone / pacing
   added).
4. Rebuild the PRG and confirm the *behaviour* on Hatari against the original binary.

If a change makes the differential suite diverge, it wasn't a pure on-target fix — it altered image
output, and you've changed verified behaviour. Back up and re-scope.

## Adding behaviour ON PURPOSE — the deliberate divergence

The section above is about a change that must not alter behaviour. The opposite case is a feature the
original never had — a trainer, a debug overlay, a level select — and it looks like an attack on the
whole project: every byte of the reconstruction is verified equal to the original's, and you are
about to make it unequal deliberately. The pattern that survives it keeps the divergence **entirely
in the shim**: its diffstat has **no file under `src/`, `include/` or `test/`**, so not one verified
core changes and the differential suite has nothing to say about it — which is exactly the property
you are buying.

**Poke only bytes the original already reads, at the original's own ceilings, found in the original's
own tables.** A feature written as "and then the ship stops dying" is new code in the game; written
as a store to a byte the game already consults (a dormant flag the dead-code hunt found, the lives
byte plus the panel's own repaint-request bit), each clamped to the constant the game clamps to, it is
the game's own machinery running with a different input. State the rule in the feature's own header
— *every byte it writes is a byte the game already reads, at an address a verified core names in one
of the project's headers* — and refuse to write a byte **nothing in the image reads**, since poking it
would be a change with no mechanism behind it.

**Inert by default, and every judged mode asserts the inertness.** Ship it in the ordinary build,
armed only on a key combination, so every *other* mode's run is evidence: require the feature's
counters (armed, one per key) to read zero in every judged mode, and cross-check that against the
binary. That is what keeps a deliberate divergence from quietly becoming an undeclared one.

**Say where the inertness assertion is VACUOUS.** A mode that compiles out the arming windows *and*
the program's own keyboard vector can read nothing but zeros; there the check is *"a regression net,
not a dormancy proof"*, and its docstring and the README should say so in the same words — the
[observable-surfaces](#the-observable-surfaces) rule applied to a check rather than to a run.

**A positive control, or the inertness assertions prove nothing.** Counters that read zero because
the feature is broken look exactly like counters that read zero because it is dormant. One mode
therefore drives the whole feature end to end and judges it, and the ordering matters as much as the
coverage:

1. **arming negatives** first — a wrong key sequence, and an incomplete one, each typed where the
   combo is accepted, must arm nothing;
2. the positive — the keys typed IN ORDER, one at a time, through the emulator's real keyboard
   (`hatari-event keydown`/`keyup` per key, so the path is the 6301, the ACIA, the interrupt and the
   program's own handler; nothing is poked into position). A typed sequence rather than a
   simultaneous hold, because three keys held together can ghost on the real IKBD matrix;
3. a **window** control — the arming window's own flag, read live off the machine, must be open where
   it should be and shut elsewhere (reading the flag is weaker than pressing the keys there; keep the
   difference straight);
4. the poked bytes **read back off the machine** at the addresses scraped from the headers;
5. and the feature as a **behaviour**, not as a byte (survive past a frame a neutral-stick life never
   reaches, then turn it off and require the same ship to die). A byte that reads back correctly and
   changes nothing is the failure this last step exists for.

**Distinguish "compiled out" from "dormant" at the symbol level.** A build that links an empty body
prints the same zeros as a dormant one; ask the ELF whether the feature's own symbol is present at
all, so the report says which of the two runs it is looking at rather than assuming.

**Compile it out with a link-time arm, never a preprocessor switch inside shared code.** The
empty-body arm lives in the feature's own translation unit, behind its own `#else`, and it zeroes its
whole report struct so a member added on one side and forgotten on the other cannot reach the record
as stack garbage. The alternative is the second bullet of
[Two ways a seam leaks the harness into the shipped program](#two-ways-a-seam-leaks-the-harness-into-the-shipped-program)
above.

**Resolve key POSITIONS from the game's own tables.** An ST keyboard sends positions, not letters, so
a combo spelt as scancodes is a combo that moves when the keyboard layout does. Spell it as
**letters** and resolve them at boot by reverse-lookup through a table the game already carries (a
name-entry scancode map), before the keyboard vector is its own. State the residual (a pure QWERTY map
makes each letter accept its AZERTY position too), and have the check read the same table
**independently** in the harness and compare the two answers.

**Reuse the dead assets the census already found.** [`methodology.md`](methodology.md)'s dead-code
hunt produces a catalogue of content nothing in the program can reach; a deliberate divergence is the
one place that catalogue can be *spent* (sounds no player of the original could hear, played through
the game's own verified sound start). **Judge it on the right surface**: while a tune drives all
three voices, no PSG write in the window belongs to the new jingle alone, so compare a state the
feature owns (the driver's voice restart pointer, against an independent port of the stream lookup)
rather than a trace it shares.

Finally, **measure what the divergence costs the frame**, because a feature that is inert by default
still ticks — a number in the report, not an assurance.

## Scaffolding hygiene

Diagnostic probes (border colours, raster bars, subsystem stubs, A/B build flags) are throwaway.
Keep them behind build flags while investigating, then **remove them before committing** — commit
only the real fixes plus any genuinely reusable tool (the oracle instruction counter earned its
place; a border-flasher did not). A committed `-DPROF_BARS` is a smell: it says the investigation
leaked into the artifact.
