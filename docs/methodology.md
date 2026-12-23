# Methodology — naming functions & variables

This is where the real work is. The mechanics (load, decompile, apply names) are cheap;
turning `FUN_0001110e` into `game_update` with named state is the craft. The tools are in
`ghidra-pipeline.md`; this doc is *how to think*.

## Golden rule: anchors → outward

You never read a 48 KB binary top-to-bottom. You anchor on **ground truth** and propagate
along the call graph. Sources of ground truth, strongest first:

1. **OS traps** (annotated already) — "this function `Fopen`s a file / sets the palette."
2. **Hardware register access** — `$ffff8240` = palette, `$ffff8800` = sound,
   `$ffff8200` = video base, `$fffffc00` = keyboard. Unambiguous. → `hardware-map.md`.
3. **Imported symbols** — any DRI symbols name whole subsystems for free.
4. **Strings** — filenames loaded, menu text, author credit, score labels. They pin down
   loaders, menus, HUD, and high-score code.
5. **Interrupt installs** — whoever writes `0x456` (VBL) / MFP vectors owns the tick.
6. **Call graph** — name leaf utilities first (a `dbf` copy loop = `memcpy`; a masked
   blit = `draw_sprite`), then the callers that compose them.

## Verify before you name

Position and size are hints, **not** evidence. A function assumed from its call position to be
`read_input` can turn out to write the video base (`flip_screen`); one that looks like
`show_message` can be a BCD score add with carries. **Read the body and confirm what it touches**
before committing a name. Wrong sticky names are worse than `FUN_`.

### An operand scan that spells ONE encoding finds half the sites

One address can be reached through the **long** and the **short** absolute forms
(`lea $535c.l` and `lea $535c.w`, `move.w d0,$535c.l` and `move.w d0,$535c.w`). A whole-image scan
for `$0000535c` finds only the long ones; a scan for the bare word `$535c` finds all of them but also
every coincidental data word. Neither answer alone is the operand census, and "N operand sites"
written from one of them is wrong in a way nothing flags. Sweep BOTH encodings, and say which of the
two each hit is — the same trap hides a *caller* (`jsr <abs>.w`), not just a reader.

**Then make the census a CASE, not a sentence.** A scan written into a plate is true on the day it
is run and unchecked for ever after; the same scan inside the battery re-runs on every commit. The
cheap form is to take the long-encoding hits and require the word in front of each to be the
instruction the plate claims (`lea <abs>.l,An`, say) — that separates an operand from the
coincidental data a bare address scan also finds, and it turns "one operand site" from prose into a
failing test. Say in the case WHICH instruction forms it sweeps, so it is visibly silent about the
others (`pea`, `movea.l #imm`, a pointer assembled at runtime).

**AND THE FORM LIST IS WHERE THE NEXT MISS WILL BE — it is not only `lea` that names a table.** A
census keyed on the instructions that LOAD AN ADDRESS misses every instruction that reads THROUGH one
in a single step: `move.w d8(PC,Dn.w),d16(An)` publishes straight out of a table with no `lea`
anywhere. When a plate says "N readers", the scan behind it must cover every ADDRESSING MODE that can
reach the address, not every opcode you happened to think of, and the case must name the modes it
swept so the next reader can see the gap rather than trust the number.

**AND A DIRECT-READER CENSUS IS NOT A REACHABILITY PROOF.** "No instruction names this address"
bounds the routines that name it DIRECTLY. It says nothing about a block sitting beside an INDEXED
table, which is reached through the neighbour's `lea` the moment the index runs past the table's end
— and whether it can is a fact about the index's range, which lives somewhere else entirely. Check
where a mask sits: a mask applied AFTER the index bounds the value stored back, not the one already
used. A negative therefore needs BOTH halves, stated apart: the direct-reader census, and the
index's provable range. If you cannot pin the range, say the bytes have no direct reader and stop
there — that is a smaller claim and a true one.

### An extent from a linear scan is a hypothesis; look every address inside it up first

A scan that runs on to the next `rts` gives the *next routine's* bytes (and the tables, cursors and
record templates between them) to the one you are reading. **Before recording an extent, look up
every address inside it in the name map.** It is a one-line grep and it is the cheapest correction
available; a plate written from the scan instead propagates into the port, the tests and the docs
together. An extent nobody re-derived can be wrong in a way no arithmetic checks.

**A dispatch table gives you entry points, not extents.** Subtracting two entries gives an
entry-to-entry SPAN — data plus code plus whatever shared leaves happen to sit between — which can be
several times the handler. When a plate already carries an extent decoded from the bytes, that is the
cheap authority: read it first, verify it from the bytes, and quote the span only as the span.

### The extent is right and the body is still not yours: scan for edges pointing IN

An extent measured from the entry to the `rts` can be exact and still describe a routine that
another routine runs part of: a `bra.w` elsewhere in the image can jump into its middle, and its
final `rts` can have a second entrance.

So when you finish an extent, run one more scan: **every control-flow target in the image that lands
inside your span, from an instruction outside it.** Resolve `Bcc`/`BSR`/`BRA` (long *and* short),
the absolute `jsr`/`jmp`/`pea`/`lea` in both widths, and both PC-relative `lea` forms, asking about
the whole range rather than the one address. Two things come out of it: the port of the *other*
routine must call your helper instead of writing a second copy, and the plate has to say so, because
the next reader's only clue is a displacement kilobytes away. Make it a case: assert the exact set of
inbound edges, so a later batch that adds one fails rather than silently forks the code.

### The same routine at two addresses: check before you transcribe it twice

A dispatch table of near-identical rows is not always near-identical *code* — and it is not always
different code either: two rows can be the same body with a few table addresses and constants
changed. **Assemble the body you already have at the new entry's address and diff it against the
image.** Displacements move with the base, so a duplicated routine comes out differing only in its
operands. Do it as a case, and assert the *shape* of the difference (how many runs, how long) rather
than a byte count alone: a count matches by accident, a run structure does not.

A parametrised port halves the surface a mutation sweep has to cover and raises the value of each
mutant (one flipped constant is driven by both rows' cases), and the differences you *do* find are
exactly the facts worth naming.

### A plate correction is landed when the OLD PHRASE GREPS TO ZERO

A scripted search-and-replace whose pattern is off by one character is a silent no-op, and a status
note written from the findings list rather than from the file certifies corrections that are not
there — worse than not fixing them. Three rules, in order of how much they buy:

* **Grep the OLD phrase and require zero.** Not "the new phrase is present" — the old one absent.
  That is the only check that catches a pattern that missed, an edit applied to the wrong one of two
  copies, and a second site nobody knew about. Do it per correction, and quote the count.
* **Assert each replacement individually.** One `assert count == 1` per (old, new) pair, before
  writing anything. A pass that edits six plates and asserts once has five unchecked edits in it.
* **Do not let the retraction quote the retracted phrase.** A note reading "an earlier revision
  said X" keeps X greppable for ever and makes rule 1 unusable at that site. Describe the old
  claim rather than repeating it.

In this repository the plates ARE the deliverable: a wrong comment beside right code is the thing the
next batch reads instead of the bytes.

### When two NOTES disagree, the body is the tiebreak

Two notes, each read from the image, can disagree with each other. Resolve it by re-reading the body,
never by picking the more recent note:

* **A period and a reload value are not the same number.** A counter *reloaded with 2* that steps on
  the frame whose pre-decrement value is already 0 runs 2, 1, 0 → step: a period of 3. Write both
  numbers and the mechanism, because either alone reads as the other's contradiction.
* **A claim about ranges is worth executing, not arguing.** Turn the reasoning into a differential
  case that asserts the range with both boundaries pinned; the plate is then executed on every commit
  rather than believed.
* **A left/right label swap survives every reading that does not check the store.** Only the
  instruction that writes each slot settles it.

**And a name from a NOTE is not a name from a BODY.** A `# ctx` name inferred from call position can
be wrong in a way that keeps other wrong beliefs alive (a routine believed to set a screen mode that
is really a VDI call makes "this program does no VDI drawing" look true). When you retire a name, the
grep that must come back zero is over `names.txt` and the port — the note that *records* the
correction is allowed to name it, and is the one place that should.

## Classifying a region: two inferences that look like evidence and are not

Before you can name anything you have to decide which bytes are code.

**"High entropy ⇒ packed" is not an inference.** Shannon entropy answers exactly one question —
*is the byte histogram flat?* — and plenty of plaintext answers "yes". A table of scanline indices
`0..199`, each value occurring exactly once, is *maximally* entropic **by construction**; so are
palette ramps, pixel-shift tables, delta-coded coordinates and anything else that enumerates a range.
Entropy is a cheap *screen*, never a verdict: if it is high, go look at the bytes — a flat histogram
and bytes reading `00 02 04 06 08 …` are perfectly compatible.

**Idiom density has a blind spot shaped exactly like a jump table.** The usual test — "code runs
~15 `rts` per 1000 words with hundreds of `bsr`/`lea`; data runs 0" — classifies a block of sprite
blitters as DATA on "0 `bsr`, 0 `movem`". **Leaf code entered only through a pointer table calls
nothing and saves nothing**, so its `bsr`/`movem` counts are zero *by construction* — the one region
the method mis-reads is precisely the one it is blind to. Meanwhile ASCII text scores false `bsr`s
(`$61xx` is `'a'` + any byte) and graphics score `rts`. Practical rules:

* Score on **density per 1000 words**, not raw counts, and weight `rts`/`dbf`
  (which leaf code still has) over `bsr`/`movem` (which it may not).
* Ask "could this be reached only through a pointer table?" before believing a
  DATA verdict. Decode any nearby longword table and check whether its entries
  land inside the region.
* When you ask "did Ghidra create a function here?", filter by **function body**,
  not by entry address: a function starting just below the boundary can reach well inside.
* **A correct CODE verdict is not coverage.** Code reached only through
  `movea.l (0,a2,d1.w),a2 / jmp (a2)` can sit in no Ghidra function at all inside a region correctly
  classified as CODE. Ask the *coverage* question separately: subtract every function body and every
  unattributed instruction run from the region and read the holes.

## Naming variables

Name a global by how it's *used*, across functions:
- incremented every VBL → `frame_ctr`; counts down to 0 then triggers → `timer`.
- masked with joystick bits (`and`, `btst`) or compared to key scancodes → `input_state`.
- written to `$ffff8240` region → a palette buffer; toggled 0/N and used to pick a screen
  base → `flip_idx`.
- BCD digits `0x30..0x39` assembled for display → a score/time string.

## Jump tables → many names at once

Decode an offset table to reveal a whole family of handlers (and, for course/level
scripts, the *data format* that indexes it):

```python
import struct
d = open("bin/GAME.PRG","rb").read(); HDR = 28
base_img = 0x<table_image_off>            # Ghidra addr - load_base
for i in range(N):
    off = struct.unpack(">h", d[HDR+base_img+2*i : HDR+base_img+2*i+2])[0]
    print(i, hex(0x10000 + base_img + off))   # handler address (Ghidra)
```
Then read each target and name it (`evt_collision`, `evt_flag_gate`, …). Where handlers
are jump-only stubs (never `call`ed), `ApplyNames` disassembles + creates them.

## The loop, and honesty

Read `decomp.c` → name what you can confirm → `reapply.sh` → re-read (now more of the
program is legible, unlocking the next layer). Repeat until coverage is high. When you
name a leaf helper from **call-context** rather than a full read, tag it with a trailing
`# ctx` in `names.txt` (category-true names like `draw_hud_*`/`snd_*` are fine, but mark
them refinable rather than presenting a guess as fact). Untagged = verified from the body.
If you explore/rename in the GUI, fold those edits back with `dump_names.sh` so `names.txt`
stays the source of truth.

## What "done" looks like

`main` and the frame loop read as pseudocode; every function has a meaningful name; the
key globals (state, buffers, tables) are labelled; jump tables and asset formats are
documented. Full Metal Planète (`projects/fmp`) is a finished example.
Once it is done, one more pass becomes available that the naming loop cannot do — asking what the
program carries and never runs: **The dead-code hunt** at the foot of this file.

## "Verified" ≠ "complete": the checkpoint trap

A green differential test proves *our code ≡ the original, up to where the oracle can run it*.
It says **nothing** about behaviour past that point. Interactive functions that never return under
the oracle (they wait on the IKBD / a flag spin / Vsync) are verified only to a **checkpoint**
PC — the deterministic prefix runs, the tail is read-verified. That is fine, *as long as you track
what the checkpoint hides*: a function verified up to the instruction before its tune calls, and
then called as a prefix stub, ships with those tunes silently missing while the suite stays green.

- **A checkpoint is a suspicious boundary — ask what's on the other side.** If the deferred tail
  contains sound / palette / trap / I/O pokes, the harness cannot see them *and* they may be silently
  absent from the PRG. Note it explicitly in `STATUS.md`, don't let "read-only tail" read as "done".
- **Audit call-graph coverage, not just per-function correctness.** Grep the disassembly for every
  sound trigger (and each trap / palette poke) call site and confirm each is both reconstructed *and*
  reachable in the playable build — or logged as intentionally omitted.
- **Don't let the headline count flatten the distinction.** "N/N verified" should still say which are
  checkpoint/piecewise-verified; a deferred tail is a *known gap*, not a finished function.
- **The playable build is its own verification surface.** A cheap on-target smoke check ("does every
  subsystem produce output — sound triggers, palette, input?"), e.g. a PSG-write / border-colour probe,
  catches this class of gap that the differential suite is structurally blind to
  ([`on-target-execution.md`](on-target-execution.md)).

## The seeding hole a mutation sweep finds: zeros copied over zeros

A differential case seeds the bytes a routine is supposed to touch, and asserts on those. That is
enough for a blit whose SOURCE is data in the image — an over-copy then moves real bytes into a
destination the oracle left alone, and the whole-image diff catches it. It is **not** enough for a
blit whose source is another region of the same seeded medium: a **screen-to-screen** copy that runs
one row too far, or one longword too wide, reads ZEROS from the unseeded part of the source and
writes them over ZEROS in the unseeded part of the destination. Both sides agree, the write-set
check sees no stray write (the *oracle* did not make one either — the mutation is in the port), and
the case stays green. A restore that moves a few rows too many, or a bare-`rts` routine quietly
blitting a whole cell, survives this way.

The fix, and the two parts of it that are not obvious:

- **Seed a MARGIN.** Widen every region a case seeds by a few rows and bytes on BOTH media, and
  leave the margin out of the write set the run may touch. An over-copy then lands on filler.
- **Key the filler on the ADDRESS, not on a row index.** Widened regions overlap (two cells
  side by side share rows), and two overlapping bands must produce the same byte at the same address
  or the later poke silently rewrites the earlier one — turning the case's own expectation into
  whatever the seeding order happened to be.

More generally: **a mutation that survives is a question about the seeds before it is a question
about the code.** Ask what the mutated code would have had to write, and whether any byte of the
case could have told the difference.

## The second seeding hole: a case keyed to the wrong place

The margin above catches a routine that touches bytes PAST where a case seeded. It does not catch a
case that seeded the right bytes in the WRONG PLACE. A differential case whose expected values are
**computed from the same image bytes it seeds** is self-consistent wherever those seeds landed: the
model reads the byte the routine will read, the oracle reads it, the reconstruction agrees, and the
case is green — while testing nothing it claims to be about. A collision probe that looks at
`(x - half_width - STEP) asr.w #4`, tested by cases that planted tiles at `x - half_width`, passes
on whatever filler sits at the real probe until a mutation survives.

The rule is about the KEY, not about the extent:

- **Derive the probe geometry from the ROUTINE's own arithmetic**, transcribed from the
  disassembly, and put it in one named function (`probe_cell()`, say). Key every seeded byte off
  that function's answer as an OFFSET from it (`{(column, row): tile}`), never off a coordinate the
  case happens to have to hand.
- **A margin does not help here.** Widening a seeded band makes an over-run land on filler; it does
  nothing for a case whose whole expectation sits one cell left of the truth.
- **Only a mutation asks the question.** A wrongly keyed case still asserts, still names a tile and
  still reads correctly. Mutate the geometry the case is about — the shift, the stride, the sign —
  and see whether anything reddens. Nothing reddening is the finding.
- **A derived key is necessary and not sufficient: seed each TERM of the arithmetic at a boundary
  where it matters.** A `subq.w #1` that makes the probe row the pixel ABOVE `y` changes nothing for
  a case standing one pixel inside its row, where `y` and `y - 1` name the same cell. Only a case
  standing EXACTLY on a cell boundary makes that term observable. Read the arithmetic term by term
  and ask, for each, which seed value makes it observable at all.

## Contract coverage: the third hole is the INPUT DOMAIN, not the seeds

The two holes above are about where a case puts its bytes. This one is about which inputs it is
allowed to use, and it is the one a byte-exact port meets most often. A differential drives a routine
with inputs the *game* can reach; a routine's arms are decided by the *instruction*. Any arm the
shipped data cannot reach is therefore verified by nothing while every case in the battery stays
green — the class is **green differential, unfaithful arm**, and it is invisible by construction,
because the faithful and the unfaithful spelling agree on everything the game can produce.

Nothing but a **line-by-line read against the disassembly** finds one (the review gate). The shapes
to look for:

- a `dbf` arm the original leaves **unguarded**, written with the guard a C author would add;
- a `cmp` transcribed **unsigned** where the instruction is signed;
- a byte the original **re-reads from memory once per group**, hoisted out of the loop;
- a **register input dropped** from a call the port made through its own argument list;
- a **bounds guard invented** where the original walks off the front of its table;
- a table **indexed past its end**, where the original aliases into whatever follows it.

Every one of them is the same sentence: *the original's arm and the port's arm differ only on an
input the game's own data cannot deliver.*

**The remedy is a case that pokes the input anyway, and a row that says so.** An odd value where the
game only ever produces even ones, a wait entered at BUDGET − 1 (the only thing that pins a budget
from below), a base off the grid every shipped base sits on: each separates a faithful arm from a
plausible one. So "the game cannot produce that input" is a reason to **label** a case contract
coverage, not a reason to skip writing it.

**And be honest where it really is unreachable.** Some arms cannot be driven at all — an unguarded
`dbf` whose only divergence from a guarded one is a 65,535-row pass far past the image. The port
spells the unguarded instruction because that is the instruction, and the row reads *"no case
separates it"* rather than *"equivalent"*. A survivor argued from the comparison's limits is a finding
about the surface; a survivor argued from the shipped data is a case nobody has written yet.

## Porting a boot chain that ends in a disk controller: find the SEAM, don't model the chip

Almost every disk-loading game's boot chain bottoms out in code the differential cannot see — a
WD1772/DMA state machine and, above it, whatever filesystem the publisher used. It looks like a wall,
and the instinctive next move is to price a device model. **Usually that is the wrong move**: the
driver's entire output is *the file's bytes at an address*, and a harness that can serve files can
deliver that without modelling a chip.

**The move is to find the seam.** Walk DOWN the call graph from the load path and ask of each
routine: *are its inputs file-shaped or sector-shaped?* A name and a destination is file-shaped. A
track, a side and a sector count is sector-shaped. The seam is the **lowest routine whose inputs are
still file-shaped** — the last one whose whole contract a substitution can honour (typically a
`load_file` entered with a DOS name and a destination).

**Then earn the right to cut there, with three measurements, not with an argument:**

1. **Count the edges IN.** Over the code that RUNS (a recursive-descent walk, not a listing grep),
   how many transfers cross into the region? One is a seam. Several may still be, but each has to be
   named. Do the same census over the whole image's transfer ENCODINGS, and classify each hit by
   whether its address is an instruction start in a decode anchored at a routine you have read —
   a linear sweep of a big image decodes data as instructions, so "there are only four" is only a
   claim once the false positives are identified rather than waved away.
2. **Count the edges OUT.** If the region is a *closed subgraph* — it leaves only by `rts` — the
   exclusion is an edge. If its interior calls back into ported code, the exclusion is a hole and
   every such call has to be modelled first.
3. **Look for the edges no call graph can show you.** An *interrupt* handler that counts a floppy
   idle timer down and deselects the drive is an edge no walk over calls can find, because a vector
   is not a call — so scan the encodings too, and read whatever the boot installs in the vector table.

**The substitution has to be stated twice.** Implement the seam in C for the reconstruction, and poke
the SAME substitution into the oracle as hand-assembled traps over the original's own seam routine.
Then both sides go through the harness's staged-file model, whose state is in the image, and the
ordinary byte diff is what holds the two statements equal. A seam that is only declared is a seam
nobody checks; a seam performed identically on both sides makes every byte above it differentiable.
Pin the hand-assembled stub BY DECODE — it is the one input to a differential that nothing else
checks, and a wrong branch displacement shows up as a puzzling diff a long way from its cause.

**And write down what the substitution is NOT.** It does not seek, does not spin a motor, does not
take the time the real one takes, and cannot fail the way a real disk fails. That paragraph is what
stops "the seam is substituted" decaying into "the loader is ported" three phases later.

**The one thing that gets harder.** A file model with two answers — served and refused — cannot say
"the disk said no", because a refusal has to sink the whole run (otherwise an unstaged file is a
false green). So the caller's ERROR arm has no differential available to it and must be driven
candidate-only. Recognise that as a property of the *model* rather than a gap in your cases, and
register the fix: a staged name declared present but unreadable.

## The dead-code hunt — what the binary HAS and never runs

Once a binary is fully named, a pass is available that the naming loop itself cannot do: asking what
the program *carries* and never executes — a flag read by several sites and written by nothing, a cut
enemy whose state the game still clears, finished sound effects nothing can start, art no load site
opens.

**Drive it from censuses, not from curiosity.** Each lead is an enumeration over the finished name
map, and each has a shape that makes it exhaustive rather than suggestive:

- **Globals** — which are *read and never written* (a flag nothing sets is either an input the
  harness supplies or a dormant switch), and which are cleared every phase with no consumer left.
- **Jump and dispatch tables** — which entries no shipped data can index, and whether the reason is
  in the *caller* or in the table.
- **Named routines** — which have no caller under a recursive-descent walk from the entry point.
  Resolve every pointer table before believing that list, or the walk reports the one class it is
  structurally blind to as dead (see "Idiom density has a blind spot shaped exactly like a jump
  table" above: leaf code entered only through a table is reached by no `bsr` anywhere).
- **Assets** — every file on the disk against every load site; every text record against every draw
  site. Note whether any draw is *indexed*: if every site is a direct `lea`, reachability is exact
  rather than an estimate, and saying which of the two you have is the difference between a census
  and a guess.
- **Input comparisons** — every scancode/key compare in the image at once. That census is what closes
  "is there a cheat key" as a question rather than leaving it an impression.

**A call-site census is not reachability for an interpreter.** A sound or script VM's streams start
each other: the closure has to walk the *data* the way the interpreter walks it, following the
spawn and jump opcodes, not just the C-level call sites. The streams it does not reach are the finding.

**Demonstrate on the ORIGINAL binary, never on the reconstruction.** A poke into the recreate proves
something about the recreate. Every positive claim should be shown in an emulator against the shipped
binary or be a static fact with its address given.

**Make the driver's EXIT STATUS the verdict, not "the emulator did not crash".** Each experiment
carries the result it had to reach and exits non-zero when it does not; otherwise the battery comes
back green with the failure buried in a file nobody re-reads.

**Run a control.** "The flag makes the ship invulnerable" is control runs losing all lives against
flagged runs keeping them. One flagged run says nothing about the flag.

**Report the negative results as plainly as the positive ones** — a hunt that reports only what it
found is not evidence about what is there.

**A documented feature is not a discovery.** Check the game's manual before presenting something as a
secret, and say which of the two you have.

**Two housekeeping rules the hunt earns.** A claim whose only record is a one-off script in an
ignored output directory is a claim, not a result — either promote the driver into `tools/` or write
the address and the decode into the prose so a reader can check it by hand. And the *reachability*
facts a hunt establishes about already-verified functions belong in the reconstruction ledger's own
notes (`STATUS.md`), not only in the hunt's write-up.
