# 68000 Disassembly

The ST CPU is the Motorola **68000**: 16/32-bit, big-endian, 8 data (D0–D7) + 8
address (A0–A7) registers; A7 = stack. Instructions are 1+ 16-bit words.

## Why a "first-pass" linear sweep is tricky

A linear sweep decodes forward word-by-word. The danger is **instruction length**: if
you miscount one instruction's length you desync and everything after is garbage. Length
depends on the operand **effective-address (EA) mode** and its extension words:

| EA mode (bits) | Extension words |
|----------------|-----------------|
| Dn / An / (An) / (An)+ / -(An) | 0 |
| d16(An) / d8(An,Xn) | 1 |
| abs.w / d16(PC) / d8(PC,Xn) | 1 |
| abs.l | 2 |
| immediate | 1 (byte/word) or 2 (long) |

`tools/prg.py`'s `decode()` computes lengths from these rules; the splice's call-site walk advances
by them. It falls back to `dc.w` for unknown opcodes and annotates traps. A linear sweep, though,
cannot tell code from data: data regions (tables, strings, bitmaps) decode as nonsense. That is why
the listing to read is Ghidra's (`listing.asm`, `ExportListing.java`), which follows references and
prints instructions only where its analysis put them. What follows about sweeps and desyncs applies
to any linear decode, `decode()` included.

### A desynced sweep **drops** instructions — never take a census from a listing

Desync does not only print nonsense from the desync point on. It swallows the real instructions
that follow into the extension words of a bogus one, so they are **absent from the listing
altogether** — and the listing simultaneously invents instructions inside data. Any question of the
form *"does this program ever do X?"* must therefore be answered by a **byte scan of text+data**,
never by grepping a listing. A byte scan can over-count (data that happens to spell the opcode),
which is the safe direction for a "never does X" claim; a listing under-counts, which is not.

Both errors happen with trap censuses. A listing misses a real `trap #13` whose selector pushes
(`3f3c 0002 / 3f3c 0001 / 4e4d`) a desync swallowed into a bogus `ori.b #$4e4d,d1`, and a byte scan
finds `trap #2`, `trap #7` and `trap #15` words that are really ASCII pairs in strings stored in the
text segment (`4e4f` = `NO`, `4e47` = `NG`, `4e42` = `NB`). Do not assume the odd trap *numbers*
are the spurious ones: `trap #2` is a legitimate GEM vector on the ST.

To census OS calls properly, scan for each `4e4<n>` opcode word and then read the `3f3c <sel>`
selector immediate a compiler emits directly in front of it — checking that *every* site has one,
so no selector is loaded through a register where the scan could not see it. A hit with no selector
in front of it is the tell for an ASCII (or other data) misdecode. That scan is the evidence a
`tos_malloc_unused` waiver needs (the claim that the game *never* allocates); a game that does
allocate moves the arena with `heap_base` instead and needs no scan.

## The "impossible instruction" tell

If a listing shows an instruction the 68000 **cannot encode**, the decoder is wrong — not
the binary. The most useful case is the *destination register class*: only `MOVEA`, `ADDA`,
`SUBA`, `CMPA` and `LEA` may target an address register. So **`and.w #imm,a0`,
`or.w <ea>,a1` and `eor.b d0,a2` do not exist**; seeing one means those bits are really some
other instruction (or plain data). A bit op on an address register (`btst d0,a0`) is the same
tell — bit ops cannot address `An`, so that encoding is really `MOVEP`.

The `Dn -> <ea>` direction of `AND`/`OR`/`ADD`/`SUB` additionally cannot use ea mode `000`
(`Dn`) — those encodings are `ABCD`/`SBCD`/`EXG`/`ADDX`/`SUBX`. But that half is **not**
visible in a listing: `and.w d0,d1` *is* a legal instruction (`AND.W <ea>,Dn`, opmode `001`),
and both directions print the same text, so only the opcode word's opmode field can tell them
apart. The `An` destination is the half you can spot by eye.

In the 0x8xxx (`OR`) and 0xCxxx (`AND`) groups this bites hard, because the 3-bit opmode
field is *not* laid out like `ADD`/`SUB`:

| opmode | lines 9 / B / D | lines 8 / C |
|--------|-----------------|-------------|
| `011`  | `SUBA.W` / `CMPA.W` / `ADDA.W` — `<ea>,An` | **`DIVU.W` / `MULU.W` — `<ea>,Dn`** |
| `111`  | `SUBA.L` / `CMPA.L` / `ADDA.L` — `<ea>,An` | **`DIVS.W` / `MULS.W` — `<ea>,Dn`** |
| `100` (ea mode `000`/`001`) | `SUBX.B` / `CMPM.B`¹ / `ADDX.B` | **`SBCD`** (line 8) / **`ABCD`** (line C) |
| `101`, `110` (ea mode `000`/`001`) | the same, `.W` / `.L` | line 8: illegal. line C: **`EXG`**² |

`prg` decodes every entry in that table except line 8's `101`/`110`, which encode nothing.

¹ `CMPM` needs ea mode `001` (postincrement) — line B with ea mode `000` is an ordinary
`EOR.x Dn,Dn`, not an impossible form.
² the three legal `EXG` encodings are `101`+`000` (`Dx,Dy`), `101`+`001` (`Ax,Ay`) and
`110`+`001` (`Dx,Ay`); opmode `110`+`000` would be `EXG`'s nonexistent opmode `10000`, so it is
illegal (`prg` prints it as `and.l dX,dY` — indistinguishable from the legal `<ea>,Dn` form).

These are **length** bugs as well as mnemonic ones, and a decoder has to get each right:

- read as an `xxxA.L` form, opmode `111` consumes a 4-byte immediate where `MULS.W #imm,Dn` has only
  2 — enough to desync the sweep, and it turns coordinate arithmetic (`mulu.w #$a0,d0` = y × 160)
  into meaningless masking;
- `MOVEP` (`0000 rrr 1 1xx 001 aaa` plus a displacement word) is 4 bytes, not the 2 of the dynamic
  bit op it resembles (`btst d0,a0`);
- `MOVE to SR` / `MOVE to CCR` / `MOVE from SR` (`0100 0110 11`, `0100 0100 11`, `0100 0000 11`)
  put `11` in the size field of the `CLR`/`NEG`/`NEGX`/`NOT`/`TST` line, where that table has no
  entry. A decoder that falls through to `dc.w` reports two bytes for the four-byte
  `move.w #$2700,sr` — the supervisor-mode entry almost every ST program opens with — and desyncs.
  A new block in a line's `if`-chain is as dangerous for what it STEALS as for what it misses, so
  pin the neighbours (`clr.l d0`, `tst.w d0`, `tas d0`) alongside the new forms.

`tools/recreate_kit/test/test_prg_decode.py` pins the encodings; run the kit's suite after touching
the decoder: `cd tools/recreate_kit && make test`. A walk that refuses any reached instruction
decoding to `dc.w` is a cheap audit of the decoder as well as of the walk.

**The two-register family is where a missing decode costs names.** An undecoded `ABCD` (`c101`)
printed as `and.b d0,d1` reads as a MASK where the instruction is a packed-BCD **add**, and a routine
named from that listing is named wrong. A gap documented somewhere is not a guard; decode it.

**THE OPERAND ORDER IS THE HALF WITH NO TELL, and it is the half that matters most.** Every one of
these is written `<Ry>,<Rx>` with **Rx (bits 11-9) the DESTINATION** — so `d101` is `addx.b d1,d0`
(`d0 += d1 + X`), and reading it as `add.b d0,d1` names the wrong register as the target. The
`-(An)` forms at least *look* impossible (`and.b d1,a0` writes an address register) and a sweep
catches them; the REGISTER forms print as a perfectly ordinary `add.b d0,d1` and **no automatic
check can see them at all**. What guards the order is the reference encodings in
`test_prg_decode.py`, and nothing else.

Still knowingly unhandled: line 8's opmodes `101`/`110` at ea mode `001`, which are not instructions
at all — the 68000 encodes nothing there, so `or.w d0,a0` is the honest report of a hole. An
impossible-destination sweep finds a mis-decode only by its *An destination*: it notices a new
impossible form, and an allowlisted one that starts decoding, but it is structurally blind to every
`Dn`-destination form, including the whole register half of the family above.

One more, and it is an *operand*-rendering gap rather than a mnemonic one: `prg` prints an
**indexed EA as `idx(An)`** — no index register, no index size, no scale. The extension word IS
consumed, so the length and the sweep are right; what is lost is the difference between
`0(a0,d0.w)` and `0(a0,d0.l)` (see "An INDEXED address's index size" below). Read the bytes whenever
a listing shows `idx(An)` and the index's width matters.

## A relocated listing relocates every operand

`prg.py` prints operands at their **runtime** address once a load base is given, and tags the
ones the relocation table covers `<RELOC ptr>`. It does that for **both** shapes the table
covers — the absolute addressing modes and a longword **IMMEDIATE**:

```
013d58: 4df9 000091ac      lea $191ac.l,a6        <RELOC ptr>   <- stored 0x91ac  + base
0155ee: 257c 0005791e 000a  move.l #$6791e,10(a2)  <RELOC ptr>   <- stored 0x5791e + base
```

Longwords the table does NOT list are left exactly as stored, which keeps hardware registers
(`lea $ffff8800.l,a1`) and 68000 vectors (`$70.l`) readable. A tool that prints the raw longword
instead is one load base short on every relocated operand, and it is a quiet failure: the un-based
constant usually still points inside the image, so nothing faults, the name you look up belongs to
some other variable, and the code simply reads or writes the wrong place until a differential case
drives that store. `test_prg_decode.py` (`RELOC_CASES`) pins both shapes.

**Check an immediate against a second source before naming it.** Ghidra's decompiler applies the
relocation (`&DAT_0006791e`), and so does the loaded image the harness hands a test — two agreeing
sources, or a differential case that stores the value, are what settle it.

## Semantics that silently change a reconstruction

68000 behaviours a C reconstruction has to model explicitly. None of them shows in the mnemonic —
the listing reads as ordinary arithmetic — and each yields a *plausible wrong answer* rather than a
crash, so nothing draws attention to them.

**A relocated *immediate operand*.** The DRI relocation table fixes up 32-bit longwords by image
offset, and nothing requires the longword to be a pointer sitting in data: it can be the immediate
field of an instruction. `cmpi.l #$00007832,d0` assembled against a text base of 0 becomes
`cmpi.l #$00017832,d0` once loaded at `0x10000`. Disassemble the *unrelocated* file and you get a
constant that is off by the load base, with no impossible instruction and no desync to warn you —
just a magic number that looks fine. So: always disassemble the **relocated** image
(`recreate_kit/oracle/loader.py` applies the fixups; Ghidra's `PrgLoader` does too), and when a
constant lands suspiciously near the load base, check whether its own image offset is in the
relocation table. See [`binary-formats.md`](binary-formats.md) for the table's format.

**A BYTE write into a register is a byte write, and the three bytes above it are whoever's they
were.** `move.b #$2,d7` leaves d7's bits 8..31 alone, so a routine that then reads d7 as a *word* is
reading its own immediate ORed with whatever the previous call parked above it. That makes the
instruction's meaning a property of the whole call chain rather than of the line, and it is
invisible in the listing: the mnemonic is a constant load. Two arms that look alike (`move.w #$2,d7`
on one, `move.b #$2,d7` on the other) agree while the high byte happens to be zero and part company
when an early exit upstream leaves something else there.

The reconstruction consequence is the part worth planning for: **a byte write over a stale register
turns that register into an input**, so every routine between the last full write and the read has to
hand it back — signatures grow a returned value. When you see `move.b`/`move.w`/`moveq` into a
register that is later read at a *wider* size, trace the register backwards to its last full-width
write before writing any C.

**`ADDA.W <ea>,An` adds only the low word, SIGN-EXTENDED.** The source's high word is discarded and
a source with bit 15 set *subtracts*: `adda.w #$ffa0,a0` moves A0 back 96 bytes, not forward 65440.
A C reconstruction writing `addr += offset` for a 32-bit `offset` is a different instruction; the
faithful form is `addr += (int16_t)offset`. (`ADDA.L` takes the whole longword; only the `.W` form
truncates.)

**`DIVU.W` / `DIVS.W` overflow leaves the destination register UNTOUCHED.** When the quotient will
not fit in 16 bits the 68000 sets V and **does not write Dn at all** — the dividend stays there
intact, neither quotient nor remainder. (Division by zero is a different case again: a trap through
vector 5.) A reconstruction that unconditionally computes `dn = (remainder << 16) | quotient`
diverges on exactly the inputs the original leaves alone; route divides through one helper that
returns the dividend on overflow. Code that never tests V after the divide — most compiled code —
silently carries the dividend forward as if it were a result, so this is a faithfulness question,
not an error path.

**A `subi.w`/`bgt` pair is a signed comparison of the OPERAND, not of the result.** The obvious C for

```
move.w  counter,d0
subi.w  #$30,d0        ; the value the routine goes on to RETURN
bgt.w   label          ; ...but the branch is not `result > 0`
```

is "take the difference, test its sign" — and that is wrong wherever the subtraction *overflows*.
`bgt` is `not (Z or (N xor V))` and `blt` is `N xor V`, so the pair together mean `d0 > $30` as
**signed 16-bit values**, which is not the same question as `d0 - $30 > 0` once the result has
wrapped. At `d0 = $8000` the difference is `$7fd0`, which reads *positive*, while `blt` correctly
takes the *negative* arm. Write the branch as a comparison of the two operands and keep the wrapped
difference as the value: they are different things, and here they part company at exactly one input.
The same reasoning applies to `cmp`/`cmpi` followed by any of the signed conditions — the unsigned
ones (`bhi`/`bcc`/`bcs`/`bls`) read C instead of `N xor V` and have their own boundary. A case that
only ever seeds small in-range values will never see it; seed the extremes deliberately, and
reproduce what the wrapped value then does downstream (`neg.w $7fd0` is `$8030`) rather than tidying
it.

**But `bpl`/`bmi` after the same `subi.w` are the exemption — there the wrapped difference's sign IS
the reading.** `bpl` is `not N` and `bmi` is `N`: they test the RESULT's top bit and ignore V
entirely, so rewriting them as a comparison of the operands is the error, the mirror image of the
one above.

```
subi.w  #$10,d6         ; d6 = a ring row
bpl.w   label           ; `(int16_t)(row - $10) >= 0`, NOT `row >= $10`
```

The two readings agree on every row a game normally produces and part company from `$8000` up,
where the difference wraps positive. Write it as the subtraction it is
(`if ((int16_t)(row - WRAP) >= 0)`); the boundary-comparison rewrite is exactly the mutation that
survives a sweep without a deliberately out-of-range case. Read the condition code, not the
arithmetic around it — `subi`/`cmpi` says nothing on its own about which question the branch asks.

**An INDEXED address's index size lives in the extension word, and no disassembler prints it the
same way twice.** `lea 0(An,Dn.w),An` and `lea 0(An,Dn.l),An` differ in ONE bit — bit 11 of the
extension word — and a listing that renders both as `lea idx(a0),a0` hides the whole difference.
So read the BYTES:

```
41f0 0000        lea 0(a0,d0.w),a0         ; the SIGN-EXTENDED LOW WORD of d0
2372 0800 000e   move.l 0(a2,d0.l),14(a1)  ; the whole longword
```

A routine that does `lsl.l #5,d0` and then indexes with `d0.w` builds the long result and throws it
away: a cursor of 1024 indexes 32 KB *below* the table instead of 32 KB above it. Neither reading
crashes and both look like "table + index * 32" in C. Rules:

* **Read the extension word, not the mnemonic.** `$0800` set = `.l`; clear = `.w`, and `.w` is
  **sign-extended**, not truncated — the same trap as `ADDA.W` above, one addressing mode along.
* A `lsl`/`asl` *before* an indexed access tells you nothing about the index size. The two are
  independent, and a routine that shifts long and indexes word is not a mistake to tidy.
* Two routines indexing the same table can use different sizes; a reading taken from one does not
  carry to the other.
* The same extension word carries an 8-bit displacement in its low byte and (on the 68020+) a scale
  in bits 9–10; on a plain 68000 the scale field must be zero, which is a free sanity check that you
  are looking at an extension word at all.

## Idioms you'll see constantly

- `dbf Dn,label` (a.k.a. `dbra`) — decrement-and-loop; the workhorse loop. `Dn` counts
  down to −1.
- `movem.l regs,-(sp)` / `movem.l (sp)+,regs` — save/restore register sets.
- `lea $xxxxxxxx.l,An` — load an **absolute** address (this longword is relocated).
- `pea x(pc)` / `pea $abs.l` then `move.w #fn,-(sp)` then `trap #N` — an OS call.
- `link/unlk A6` — stack frame; `A6`-relative locals.

## Jump tables (control flow you must decode by hand)

Two shapes, both common in ST games:

1. **Offset table**: `move.w (tbl,Dn.w*2),Dm; jmp (tbl,Dm.w)` — each entry is a signed
   16-bit offset added to the table base. Handler = `tbl + offset`. Decode the words,
   add the base, and you get every handler address (see `methodology.md`).
2. **Pointer table**: array of absolute addresses (each is relocated) indexed and `jsr`ed.

Ghidra's "Decompiler Switch Analysis" recovers many of these automatically after the
relocation table is applied; the rest you decode from the raw words.

### The table with no bound, and the range decode that is wider than it

Decoding the entries is only half of it. **Ask what the index can be**, because a dispatch
of this shape carries no bound of its own and the code that computes the index is usually
a *range* decode written for a different boundary. A command byte typically reaches its table like
this:

```
cmp.b   #$b8,d0        ; "is this a command?"  -- the boundary is $b8
bcs.s   dispatch
...
dispatch:
andi.w  #$7f,d0
add.w   d0,d0
lea     table(pc),a2   ; a table of TWENTY-FOUR words: opcodes $80..$97
movea.w (a2,d0.w),a2
jmp     (a3,a2.w)
```

The `cmp.b` admits everything below `$b8`, so `$98..$b7` index **past the table**, read a word of
whatever follows it (often the handlers' own instructions) as a table entry, and `jmp` wherever it
points. There is no error path; the shape simply has a mouth wider than its throat.

Two things follow, and the second is the one that gets skipped.

- **A port cannot express it, and should refuse rather than approximate.** There is no C
  for "read my own instruction stream as a jump target". Reproducing the *nearest* thing —
  falling through as though the opcode did nothing — is worse than not porting it, because
  the fabricated arm is indistinguishable from a real one to everything except a
  differential. Route it through the kit's refusal helper (`os_refused`, `os.h`) so a run
  that reaches it is thrown away, and pin a case that the refusal fires.
- **"The data never gets there" is a claim about the data, and it needs a CLOSURE guard.**
  Walk the shipped data and show no index escapes the table — but a walk is only sound if
  it can reach everything the machine can. If an opcode can *re-point* the stream from operand
  bytes, a stream can send the interpreter at data the walk never visited, so assert that every
  retargeting operand lands inside a span the walk covered. A self-proving-looking tiling ("every
  stream ends in one of two opcodes, and those counts sum to the stream count") passes just as
  happily on a walk that missed half the data, because both sides of it shrink together.
- **The refuse rule teaches over-refusal unless you say where it stops: the SAME unbounded shape used
  as a data LOAD must be reproduced, not refused, and the wrapped offset is what you guard on either
  way.** One record can select both a routine to `jsr` (refuse: no C calls an arbitrary longword)
  and a pointer to read (reproduce: indexing the image with a wild offset is exactly what the 68000
  does). Watch the shift width: after `lsl.w #2` an index of `$4002` wraps to offset 8 and dispatches
  entry 2 like an ordinary call. A guard written on the *index* rather than on the wrapped *offset*
  fires where the hardware does not — a fabricated arm in the other direction.

## `addq.l #n,(a7)` — a callee that skips its caller's next call

The other control flow a decompiler will not show you, and unlike a jump table it leaves
no table to decode. A subroutine adds a constant to **its own return address** before the
`rts`, so it returns *past* the instructions that follow the `bsr` that called it:

```
caller:
    bsr.w   check          ; return address = next
next:
    bsr.w   work           ; ...which check can decide to skip
    rts
check:
    move.w  a.l,d0
    cmp.w   b.l,d0
    bne.w   done
    addq.l  #4,(a7)        ; next -> next+4: the caller's second bsr never happens
done:
    rts
```

One act means both "I had nothing to do" and "skip the work that would have followed me".
Three consequences worth knowing before you meet one:

- **Ghidra models none of it.** `decomp.c` shows a bare `return` for the arm that skips
  and an unconditional pair of calls in the caller, so the reconstruction reads correct
  and behaves wrong. The disassembly is the only place the fact exists.
- **A hardware/leaf scan still classifies the callee correctly** (it has an `rts`, no
  hidden callee, no hardware) — this is not a scan blind spot, it is a *decompiler* one.
- **It breaks an oracle-style harness entered at the callee.** A differential runner stops
  when the PC reaches a sentinel it pushed as the return address; the skipping arm returns
  to *sentinel + n* and the run never stops. Give the runner that second stop PC, and read
  the decision back off the stack the callee rewrote — which pins the skip on the original
  as well as on the reconstruction. In C the callee becomes a function that RETURNS the decision.

### The other frame rewrite: a callee that pops its caller's return address

`addq.l #n,(a7)` adjusts the return address in place. The sharper variant **discards a
frame**: `addq.l #4,sp` at the head of a routine that then `bra`s somewhere, so the `rts`
at the end of that somewhere returns to the caller's *caller*. Interpreters end a stream this way:

```
end_of_stream:
    addq.l  #4,sp          ; throw the step routine's return address away
    sf      loaded(a3)     ; "stream loaded" := 0
    bra.w   stop           ; ...and tail-jump into the stop chain, whose rts
                           ;    lands in the tick's caller
```

so the rest of the tick never runs. Another path may enter the same tail one instruction later,
where there is no frame to unwind.

**The pin can only be written from the CALLER's entry.** A differential runner pushes a
sentinel return address and stops when the PC reaches it; enter the *callee* directly and
the `addq.l #4,sp` pops that sentinel, so the `rts` goes to whatever was underneath and the
run ends in nothing you can compare. Enter the caller and the stack holds exactly the frame
the instruction was written for. So:

- in C, the callee **returns a status** and the caller acts on it — there is no portable
  unwind, and inventing one would put the fabrication in the callee where no case can see
  it;
- the case that exercises it enters at the caller, never at the callee, and the battery says
  why in the place a reader would otherwise add one;
- the *proof* it took the tail is an off-image surface the abandoned work would have
  touched — for a sound driver, the PSG access ledger, which no memory diff could distinguish
  from an ordinary tick.

Grep for it directly: `addq.l #n,(a7)` is `5x97` (`5097` = #8, `5897` = #4, `5297` = #1),
and `addq.w`/`addi.l` forms exist too. **The encoding decides it, with no reading of the
surrounding code.** The low byte is the destination's effective address: `97` is *memory
at `(a7)`*, so a `5x97` REWRITES the longword sitting at the stack top — the return
address, wherever A7 has not moved since the `bsr`. Argument cleanup is the other
encoding, `5x8F` (`addq.l #n,a7`; `5x4F` for the word form, `4FEF` for `lea n(a7),a7`),
which adjusts the POINTER and leaves the longword it points at untouched. A `5x97` is
therefore never cleanup, and a `5x8F` never this idiom.

## A callee that RETURNS in the register a pointer was already in

Not control flow this time — a data hazard, and the sharpest kind because the code reads as if
nothing happened. A routine loads a table pointer, calls a subroutine that hands its own result back
in **that same address register**, and then dereferences the register as though it still held the
table:

```
    lea     frames.l,a1    ; the frame table
    ...
    cmp.w   #$14,d7        ; ...on ONE cursor value only
    bne.w   join
    bsr.w   allocate       ; the allocator, whose RESULT IS a1
    cmpa.l  #$0,a1
    beq.w   join           ; ...and on a full pool a1 is now ZERO
    ...
join:
    lea     0(a1,d7.w),a1  ; reached from BOTH arms
    move.w  (a1),6(a0)     ; publishes a word of the NEW RECORD, or of address $14
```

**What makes it invisible.** Each half reads fine on its own: the `lea` is obviously the frame
table, the `bsr` is obviously the allocator, and the join at the bottom is obviously "publish the
frame". Nothing between them mentions a1. A decompiler that models the callee's return value at all
will show the assignment; one that does not shows the table pointer flowing straight through, which
is the reading a human writing C from the listing will also produce — and it is *plausible*, so
nobody re-checks it.

Three habits that catch it:

- **Know which registers each callee RETURNS**, not just which it takes, and write that into the
  name map's plate ("returns the record in a1"); once that is written down, a `lea …,a1` above the
  `bsr` is visibly dead.
- **Suspect any join reached from both sides of an allocation or lookup.** The tell is a label whose
  predecessors set the same register from two unrelated sources — here a table address and an
  allocator's answer, one of which can be 0.
- **Reproduce it; do not repair it.** In C the callee has to *return the address* it left in a1 and
  the caller has to publish through that, which looks wrong until the comment says why. Pin both
  halves — the successful allocation AND the refused one — and assert the published word differs
  from the table entry the "obvious" reading would give, so a seed that happened to agree cannot
  pass as a proof.

## The X flag is a RETURN VALUE, and it survives every call

`ADD`, `SUB`, `ADDI`, `SUBI`, `ADDQ`, `SUBQ`, `NEG`, the shifts and the rotates-through-extend write
the 68000's X flag. `CMP`, `TST`, `BTST`/`BSET`/`BCLR`, `MOVE`, `MOVEA`, `LEA` and every branch leave
it exactly as they found it — and nothing about `BSR`/`RTS` restores it. So **whatever the last
X-writing instruction on a path left is what the caller sees**, however many instructions and however
many calls later, until something else writes it.

That matters wherever a routine *reads* X as an input. The BCD instructions do: `ABCD`, `SBCD` and
`ADDX`/`SUBX` add the extend bit in. A reconstruction of a BCD accumulator therefore has to say what
its caller's entry X was, and "zero" is a claim, not a default.

The procedure, when a call site's entry X is not produced by the site itself:

1. Walk **backwards** from the `bsr` to the previous X-writing instruction, through the call as well
   as through straight-line code. Reads and branches are transparent; treat them as such rather than
   stopping at them.
2. When the walk reaches a `bsr`, the answer is inside that callee — and specifically on the path to
   the `rts` it returned through. Find every `rts` and read backwards from each.
3. If the last writer is a constant-fold (`addi.b #$30` on a value masked to `$0..$f` cannot carry),
   you have **proved** the bit. If it is data dependent, you have not, and no number of green
   differential rows makes it a proof — they pin the bit over the seeds you happened to run.
4. A data-dependent one is not a dead end: **compute it in the port from the same operands** — the
   carry out of the last `addi.w`/`subi.w` before the `rts`, re-derived in a few lines rather than
   asserted as a zero that is wrong for some inputs.

The tell that you have skipped this: a BCD call site in the port whose extend argument is a literal
with no comment naming the instruction that produced it.

## Machine detection

ST-family games often branch on machine type via `$ffff8007` (STE/MSTE bus) or the
cookie jar (`_p_cookies` at `$5a0`, the `'_MCH'` id — [`tos-os-calls.md`](tos-os-calls.md), "Which
machine is this?", which also has the walk to write when *you* need the answer). Strings such as
`ST/STE/Mega STE/TT/Falcon`, a MHz figure or a TOS version pinpoint the detection routine.

→ Next: [`ghidra-pipeline.md`](ghidra-pipeline.md) (recover real functions),
[`tos-os-calls.md`](tos-os-calls.md) (what the traps mean).
