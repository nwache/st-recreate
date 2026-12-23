# Binary Formats (GEMDOS executables)

Everything you need to parse an Atari ST program before disassembly. Reference
parser: `tools/prg.py` (stdlib, no deps).

## The GEMDOS `.PRG` header (28 bytes, big-endian)

| Off | Size | Field | Notes |
|----:|-----:|-------|-------|
| 0x00 | 2 | magic | **`0x601A`** (a `bra.s +26` — legacy) |
| 0x02 | 4 | text length | code segment |
| 0x06 | 4 | data length | initialized data (often 0; merged into text by Devpac) |
| 0x0A | 4 | bss length | zero-init (not stored in file) |
| 0x0E | 4 | symbol table length | 0 or a DRI symbol table |
| 0x12 | 4 | reserved | |
| 0x16 | 4 | flags | TPA/fastload bits |
| 0x1A | 2 | absflag | if non-zero, **no relocation** |

File layout: `header(28) | TEXT | DATA | SYMBOLS | RELOC-TABLE`.
Extensions `.PRG` (GEM), `.TOS` (console), `.TTP` (takes params) share this format.

TEXT and DATA load **contiguously** at the load address; BSS is a zero-filled region
right after. Everything is position-independent — it can load anywhere, fixed up by the
relocation table.

**`ABSFLAG` set is legitimate, not corruption.** A non-zero word at `+0x1A` means the file carries
**no relocation table at all** — the program is either fully position-independent or meant to be
run only where it is loaded, and the file simply ends after TEXT+DATA (sometimes one byte into
where a table would begin). Do not treat the missing table as a truncated file: `prg.py` now
reports it (`no reloc table (ABSFLAG=0x… set in the header)`) instead of crashing on the parse.
A typical case is a small `ABSFLAG` player or driver that the game reads whole into a buffer as
*data* and `jsr`s.

## DRI symbol table (14 bytes/entry)

`[8 bytes name (space/nul padded)] [2 bytes type] [4 bytes value]`

Type word is a bitfield; the section bits decide the address base:

| Bit | Meaning |
|----:|---------|
| 0x8000 | defined |
| 0x2000 | global |
| 0x0400 | **DATA** section → addr = base + tlen + value |
| 0x0200 | **TEXT** section → addr = base + value |
| 0x0100 | **BSS** section → addr = base + tlen + dlen + value |
| 0x0048 | (both set) extended/long name — next entries hold extra name chars |

A sound driver's exports (`INITTUNE`, `EGVOL`…) are a typical surviving set.
Beware: assemblers put **inline variables in the TEXT section too**, so a TEXT symbol
is not necessarily code — don't blindly make them functions.

## Relocation table (DRI format)

At `28 + tlen + dlen + slen`. Encodes offsets (into the TEXT+DATA image) of 32-bit
longwords that must have the load base added.

- First entry: a **32-bit** offset (the first fixup). `0` ⇒ no relocations.
- Then a stream of **bytes**: `0` = end; `1` = advance cursor by 254 (span > 255);
  any other `b` = advance by `b`, and fix up the longword there.

To relocate: for each fixup offset, `*(u32*)(image+off) += load_base`. Do this and
absolute references become correct — the single biggest lever for good disassembly.

**A fixup is not always a pointer in data.** The table names *longwords*, wherever they sit —
including the immediate field of an instruction. `cmpi.l #$00007832,d0` in the file is really
`cmpi.l #$00017832,d0` at a `0x10000` base, and a listing of the unrelocated bytes shows the wrong
constant with nothing to flag it: no impossible instruction, no desync, just a magic number quietly
short by the load base. This is why every listing should be taken from the **relocated** image, and
why a constant that lands near the load base is worth checking against the fixup offsets. See
[`m68k-disassembly.md`](m68k-disassembly.md) for the disassembly consequences.

### The `1` byte advances the cursor and fixes up NOTHING — get it wrong and you silently corrupt the image

`1` is a *span* marker, not a fixup. A parser that adds an offset for it too writes `+= load_base`
into **one longword every 254 bytes** of a program it should never have touched (a program with
3 real relocations can come out with hundreds). `tools/ghidra_scripts/PrgLoader.java` handles it
correctly; any other parser has to.

The damage is invisible unless you look for it, and it goes both ways:

* **an operand disappears** — `move.b #$7,$00ff8201` (a screen-base write) became
  `move.b #$7,$04f78201`, no longer a hardware address, so a scan for hardware sites missed it;
* **an operand is invented** — `move.b $00ff860d,d7` (a DMA address-counter read) became
  `move.b $00ff8a05,d7`, i.e. a **blitter** reference in a game that has no blitter;
* **an immediate quietly changes** — `btst #5,$fffa01` became `btst #-3,$fffa01`;
* **an in-image address is pushed out of the image** and starts looking like I/O space.

Nothing about it desyncs the disassembly or throws an error. The cheap check is arithmetic:
count the fixups your parser produces and compare it against another implementation
(`prg.parse_reloc` is the reference here); if your count is far larger, you are counting the
span markers. The cheaper check is structural — the spurious offsets are **exactly 254 bytes
apart**, which no real relocation table ever is.

## A `.PRG` with almost no relocations is position-DEPENDENT — find its real base

A game whose 136 KiB of text carries **three** relocation entries is not "unusually well written
position-independent code". It is a program that runs at a **fixed absolute address** and reaches
itself with absolute long operands (`jsr $e032.l`, `lea $44000.l`) that the reloc table deliberately
does not name. The few fixups it does have are the handful of pointers that must survive wherever
GEMDOS happened to load it — typically just the self-relocating stub's own operands.

The tell, and how to read the base straight out of the entry point — a self-relocating stub:

```
+0x00000  4ef9 <stub>          jmp     stub.l            <- RELOCATED
...                            ; the stub at the END of the text:
stub      43f9 <dest>          lea     dest.l,a1         ; NOT relocated -> the RUNTIME base
          41f9 <src_off>       lea     src_off.l,a0      <- RELOCATED  -> the source offset
          203c <count>         move.l  #count,d0         ; longwords to copy
          22d8 5380 66fa       move.l (a0)+,(a1)+ ; subq.l #1,d0 ; bne
          4ef9 <dest>          jmp     dest.l            ; NOT relocated
```

Read off `dest` (the unrelocated `lea`/`jmp` constant) and `src_off` (the relocated one), then

> **`load_base = dest - src_off`**

and the loaded image *is* the runtime image: the stub's copy becomes an identity copy, every
absolute operand resolves, and no staging step is needed (a stub copying from text offset 8 down to
`$400` gives `0x400 - 8 = 0x3f8`). To enter one of its routines under an emulator, reproduce the
stub's copy (assert the stub's bytes, so a different build cannot be laid out at the wrong base)
rather than loading the `.PRG` at a base of your own.

Why it matters more than it looks:

- **Ghidra's yield is the symptom.** At the wrong base it finds a fraction of the functions it finds
  at the right one. Absolute operands landing outside the loaded block break the call graph, and nothing
  announces it — you just get a thin decompile.
- **Pass the base everywhere.** `tools/headless.sh … <base>`, `names.txt` (whose addresses are then
  *runtime* addresses), and `recreate/project.toml`'s `load_base` must all agree, or one address
  means two things. Put the base in `names.txt`'s header so the next reader cannot miss it.
- **A low base can collide with the harness.** `tools/recreate_kit` reserves fixed low addresses for
  the TOS model; a program running at `0x400` covers them, and there is nothing below `0x400` to
  move them to (that is the 68000 vector page). The kit's two `project.toml` waivers —
  `tos_malloc_unused`, `tos_poked_input_unused` — exist for exactly that, and both are claims about
  the *game* that have to be evidenced, not conveniences.
- **The Malloc arena is MOVED, not waived, for a game that allocates.** `tos_malloc_unused` is the
  claim that the game issues no GEMDOS `Malloc` at all; for a program whose bss simply covers the
  default arena (`0x20000`), that claim is false, and the
  waiver is not a substitute for the remedy. `project.toml`'s `heap_base` (and `heap_limit`, the
  first address the arena may not reach) place the arena on both sides instead. See
  `tools/recreate_kit/README.md`, "The Malloc arena is the one region a project places".
- **Do not reach for a memory dump.** This is not a packed executable (see "Expect packed files" below); the bytes are
  already plain, only the base is wrong. Entropy tells the two apart: plain 68000 code sits around
5 bits/byte, packed data near 8.

## Quick recon

```bash
python3 -c 'import sys; sys.path.insert(0, "tools"); import prg; d = open("projects/<name>/bin/GAME.PRG", "rb").read(); \
h = prg.parse_header(d); print(h, len(prg.parse_reloc(d, h)), "fixups")'
strings -n 6 projects/<name>/bin/GAME.PRG | head -40
```
The header sizes and the fixup count from `tools/prg.py`, then the embedded strings; the disassembly comes
from the Ghidra import (`listing.asm`, docs/workflow.md). Strings often reveal filenames the program loads, menu text, and author credits.

## `.ST` floppy images (the container a game arrives in)

A `.ST` file is a **raw sector dump** of a floppy: no header, no compression, just
`tracks × heads × sectors × 512` bytes in order (720 KB = 1440 sectors; ST-formatted disks
often squeeze in more, e.g. 1640). Sector 0 is the boot sector, and TOS writes the standard
DOS **BPB** there — little-endian fields, even on a big-endian CPU — so the filesystem is
plain **FAT12**: `boot | FAT ×n | root directory | data clusters`. Never assume a geometry;
read it from the BPB.

```bash
python3 tools/st_extract.py projects/<name>/bin/GAME.ST              # list the tree
python3 tools/st_extract.py projects/<name>/bin/GAME.ST -o extracted # extract it
```

(Writing one is the same format in reverse — "Building a bootable `.ST`" at the end of this file.)

The lister prints the geometry it derived plus the first 4 bytes of every file, which is
usually enough to classify it (`601a` = a GEMDOS executable, see above; anything else = data
or a packed blob). It exits nonzero and prints a `WARNING` line per suspicious cluster chain
or directory entry instead of silently truncating — treat a dirty exit as "this image is
damaged", not as noise.

**"0 files" usually means a wrong BPB field, not an empty disk.** The lister derives the root
directory's position arithmetically — `reserved + nfats × fat_sectors` — so a single wrong byte
there points it at the middle of a FAT and it finds no directory entries at all. The field that
gets this wrong in practice is **`nfats` at offset 16**: a disk can declare `1` and really carry `2`
FATs (of 3 sectors, say), so its root directory starts at sector 7 while the lister reads sector 4.

**Why TOS does not care, and it is not because it "reads the directory some other way".** The Atari
BPB — the structure `Getbpb` returns and the whole BIOS works from — *has no FAT-count field at
all*. It carries `recsiz, clsiz, clsizb, rdlen, fsiz, fatrec, datrec, numcl, bflags`, and `fatrec`
is defined as **the sector number of the SECOND FAT**, with the data area at `fatrec + fsiz +
rdlen`. Two FATs are baked into the layout TOS computes, whatever the DOS byte says — which on such a
disk is exactly right, so the volume is perfectly coherent to a real ST and only a host tool that
believes `nfats` is misled. (The root-entry count at offset 17 fixes the directory's SIZE, not its
address, so it is not the field that saves anything here.) A disk can therefore ship like this and
work for its whole commercial life.

Diagnose it by looking for the directory rather than trusting the field, which is what
`st_extract.py` now does: a root that yields zero live entries is a WARNING and a non-zero exit, and
it scans the early sectors for 32-byte records that have the shape of 8.3 directory entries and
reports which BPB field would place the root there ("sector 7 ⇒ nfats=2"). Read the volume with
`st_extract.py --nfats 2 IMAGE.ST`, which touches no bytes. Write the corrected byte into a **copy**
only when something else has to mount the image too (an emulator, a mounter) — never into the dump —
and *script* that copy so the derived tree is reproducible rather than a one-off hand edit: one byte,
refusing to patch unless the byte still reads what the master is known to hold.

### `.stx` / Pasti images (when the disk is copy-protected)

A `.ST` can only hold what a normal FDC read returns: 512-byte sectors, numbered 1..N,
that read cleanly. Copy protection lives in exactly what that throws away. A **Pasti
(`.stx`)** image keeps it: per sector the raw **address field** (its claimed track/head/
sector/size + CRC), the **FDC status** the dump got when reading it, the measured read
time and bit position on the track, plus a **fuzzy-byte mask** for bits that read back
differently every revolution, and the raw **MFM length** of each track. That is enough to
re-create, in an emulator, a read that *fails in the specific way the original disk fails* —
which is what the game's protection check is looking for.

Layout: a 16-byte file header (`RSY\0`, LE `version`(=3) u16, `tool` u16, reserved u16,
**`track_count` u8**, `revision` u8, reserved u32) followed by `track_count` variable-length
track records, each walked by its leading `record_size` u32. A record is a 16-byte header
(`record_size`, `fuzzy_size` u32, `sector_count` u16, `flags` u16, `mfm_size` u16,
`track_number` u8 — side in bit 7, cylinder in bits 0..6 — and `track_type` u8), then, when
`flags` bit 0 is set, `sector_count` × 16-byte sector descriptors, then the fuzzy mask, then
the data area that the descriptors' `data_offset` fields index into. The last record must end
**exactly** at EOF — that is the cheapest whole-file integrity check, and `stx_extract.py`
refuses an image that fails it.

Note `track_count` is a **u8**, not a u16: offset 11 is `revision`, which is typically `2`, so a little-endian u16 read at offset 10 yields `0x0252` = 594 tracks, not 82. That
fails loudly (the walk runs off EOF long before record 594) rather than quietly — but only
because the exact-EOF rule is checked. Read the u8.

Two-step pipeline — flux image to sectors to files:

```bash
python3 tools/stx_extract.py GAME.STX                  # header, per-track table, PROTECTION report
python3 tools/stx_extract.py GAME.STX --to-st GAME.ST  # the clean FAT12 sector image
python3 tools/stx_extract.py GAME.STX --to-st GAME.ST --strict   # ...placing clean reads only
python3 tools/st_extract.py  GAME.ST -o extracted      # then as any .ST
```

**"Unreadable" is not "unrecorded" — the distinction is the whole game.** A Pasti image
stores a sector's 512 bytes *and* the status the FDC returned for them. A CRC error can be
one bad bit anywhere in the sector or in the CRC itself, so most of those bytes are usually
the real content. `stx_extract.py` therefore **places** a status-flagged sector by default
and emits a per-sector `WARNING` that its content is unverified (so the run still exits 1);
`--strict` restores the conservative rule of placing nothing whose *content* a status bit
questions (lost data, CRC error). Only a
slot with no recorded bytes at all — no descriptor, an unformatted track, or a
record-not-found status, where the FDC never reached a data field — is zero-filled, and that
`WARNING` says so in different words. Three FDC bits do not disqualify a sector at all:
Pasti's "variable read time" `0x01`, the deleted-data mark `0x20`, and Pasti's `0x80`, which
is its own overload for *"a fuzzy mask exists for this sector"* and **not** a WD1772 read
error — a sector carrying only `0x80` reads back fine on real hardware. All three are still
reported as protection.

Geometry — cylinders, sides, sectors/track — is derived from the recorded sectors rather
than the BPB, because a protected disk need not carry a filesystem at all. Sectors/track is
voted on the **count of `.ST`-shaped descriptors** per track — 512 bytes, wholly inside their
own track record — and never on how many sectors read *cleanly*: how a track was formatted is
a property of the disk, while how well it read is a property of one dump, and sectors/track is
the LBA stride. Vote it on read quality and read damage across a bare majority of tracks
silently shifts every track of the image; drop the shape test and one 1024-byte protection
sector per track does the same. (A count past any real floppy format is refused outright,
so a malformed record cannot inflate a small file into a gigabyte `.ST`.) Where a plausible
boot sector exists its BPB cross-checks the result — and *plausible* means every field is
bounds-checked before any of them is believed, or a custom loader that happens to hold
`0x0200` at offset 11 gets its garbage trusted. A disagreeing sectors/track or head count is
reported, and so is a declared volume that does not *fit* inside the derived geometry (that
is the check that catches a wrong stride). The BPB's total sector count also decides whether
a trailing unformatted track is ordinary drive padding or a hole in the filesystem — cylinder
order alone cannot tell them apart. Both modes run the placement pass,
so the verdict depends on the disk and not on whether you asked for the file. The protection
findings themselves are *not* warnings, since a protected disk having them is the expected
result.

**The protection does not survive the conversion, and cannot.** Fuzzy bits, a CRC error, a
sector claiming to live on another track, an extra sector 11/12 past a 10-sector format, a
track with one sector deliberately unformatted — none of these are expressible in a raw
sector dump, by construction. So a reconstruction that must run from a plain `.ST` (or from
a GEMDOS hard-disk folder) has only two honest options: **satisfy** the check (emulate the
drive at Pasti level, i.e. ship the `.stx` and a Pasti-aware emulator) or **bypass** it
(patch the branch the check feeds). Which one is a project decision — but record in
`STATUS.md` that the plain `.ST` is *not* a faithful copy of the disk.

A protected disk can mix two kinds of damage, and they must not be conflated:

- **Never formatted.** A track formatted with one sector fewer, or a sector number skipped, has no
  address field on the disk and therefore no descriptor and no bytes in the image. Nothing can
  recover it: it was never written to the physical disk either, so a loader reading it gets a read
  error on the original too, which is the point. If such a hole sits inside an allocated file, the
  file's bytes there are lost in the `.ST` (except where the real data is zeros anyway).
- **Present but failed CRC.** A sector the FDC flagged (status `0x08`) *is* recorded — its 512
  bytes are in the `.stx` — and they are usually the real content: diffed against another release of
  the same game, typically all but a few bytes match. That is why the default is to place such a
  sector and warn, not to throw it away.

**The damage is silent downstream.** The hole is *interior*: `stx_extract --to-st` zero-fills
whatever it could not place, the directory entry still claims the full length, and
`st_extract.py` then extracts a full-size file with a zero-filled middle and exits **0** — a
`.ST` carries no marker for "this sector was never readable", and none either for "these
bytes came from a sector that failed its CRC". The `WARNING` lines from `stx_extract` are the
only place either fact exists, so keep them: re-deriving them later from the `.ST` alone is
impossible.

**Two failure modes a comparison of two dumps must not confuse.** A sector the FDC flagged is
still *placed*, so its bytes are present but unproven; a sector nothing could be placed into is
gone. Reporting both as "missing" makes a clean run impossible on any protected disk, and
reporting both as "fine" hides the real loss — so count them apart, and treat only the second as
an error.

### Protection pattern: the address field claims another track

The cheapest protection to format and the easiest to misread as a bad dump. A track is written
with the **wrong track number in every sector's address field**, so a controller that seeks there
and asks for that track gets record-not-found, while a flux-level image records all its sectors
perfectly (Hatari's log fills with `Ignoring unexpected sector C:73 H:0 R:3 N:2`).
`stx_extract.py` reports the class directly, one finding per sector:
`cyl N side 0 sector M: address field claims track K, physically on cylinder N`.

Four things to establish before drawing any conclusion from it:

- **It is a format, not damage.** Every sector of the track is affected, the claimed track is
  *consistent* across the track, and the flux read is clean. One bad sector on one track with a CRC
  error is the other thing entirely.
- **Whether any file lives there.** Compare the highest cluster the FAT allocates against the
  affected cylinders. If the last used cluster maps below them, the hole in the converted `.ST`
  costs nothing. If the protected track *is*
  allocated, the `.ST` has an interior hole and everything in "The damage is silent downstream"
  above applies.
- **Whether the program actually reads it.** Protection on the disk does not imply a check in the
  binary — the format may exist only to defeat a whole-disk copier. Settle it both ways: scan the
  whole image for `$ff8604`/`$ff8606`/`$ff860x` at *any* alignment (not just at instruction
  boundaries a desyncing linear sweep found) and for `Floprd`/`Flopver`/`Flopfmt`/`Rwabs` trap
  sites, **and** boot the stripped `.ST` — or a GEMDOS folder with no floppy at all — and see how
  far it gets. Where the two disagree, the boot wins and the scan was
  incomplete.

- **What the protected sectors actually hold.** Easy to skip, because the interesting question
  looks like "does the game read them?" and the answer is usually no. Read them anyway: such a track
  can be a **byte-exact whole-track clone of the track its address fields name**. Two cheap tests separate a clone from a
  coincidence and from a reader artifact:
  - **Sector skew.** A whole-track *image* copy carries the **source** track's skew; a
    sector-by-sector copy would carry the destination's, so compare each track's first sector
    against the disk's skew pattern.
  - **Is the named track a neighbour?** A mis-step reproduces an *adjacent* cylinder, so distance
    settles it — a cylinder reproducing a track seven away is not something a monotone 0→79 read
    revisits. **Distance settles nothing when the named track IS the neighbour**, and that is the
    case to have another measurement ready for. Two
    cheap ones: **angular position**, since first-sector `bitpos` trends smoothly with the physical
    cylinder and a clone continues that trend rather than reproducing its source's value; and the
    **independent flux transition counts**, which for two surfaces holding identical data come out
    within a fraction of a percent and never exactly equal.

  A clone tells you the hole in the `.ST` costs nothing *twice over* — the data is elsewhere on the
  disk as well. It does **not** tell you why the clone is there: a deliberate anti-copy format and a
  duplicator-buffer artifact are both consistent with all of the above, and nothing here separates
  them. Say which you could not settle.

Whatever the verdict, the `.ST` is not a faithful copy of the disk; say so in the project's README
and keep the `.stx` as the one that is.

**The boot sector is worth an account of every byte** while you are there, because a mastering tool
leaves a fingerprint and its *absence* is a fingerprint too: the OEM name (`NNNNNN`, `Loader`…), the
volume serial, the branch word, and FAT entries 0 and 1 (a formatter writes the media byte and
`fff`). A boot sector that is nearly all zeros — no branch, blank OEM name, zero serial, zero FAT
entries — suggests the filesystem was written numerically rather than formatted by TOS, which is a
plausible reading and not a proven one.

**Expect packed files — but check *whose* packing.** A re-released or modified disk often holds no
plain `.PRG`: its files are wrapped by a packer that was not the game's, and the real executable
exists only in memory once the wrapper has run. Such a program has to be unpacked (statically, or
from a memory dump of the running program) before this pipeline can start; this repository holds no
unpacker. The **original** disk of the same game may be the opposite, a plain `601a` executable.
Both then use the game's *own* data containers. Establish which release you
are holding before you attribute a format to the game, because two crunchers can wrap the same header
shape.

## Game resource containers

A game's data files usually go through a cruncher the game itself carries, and the depacker
is therefore *in the binary* — which makes the format provable rather than guessable: read it from
the game's own routine and confirm it with a reimplementation. Things that generalise across
in-game containers:

- **There may be no magic.** A game that reaches its files only through its own file index table
  never needs one; the header can be bare lengths and a checksum.
- **The length field is measured from the end of the header, not from the file.** The routine
  never learns the size of the buffer the file was read into, so trailing slack — a
  cluster-rounded read, a slice of a larger file — must not change the result. Take EOF from
  the header field.
- **Streams are often consumed BACKWARDS** (from EOF down to the header), with the output filled
  backwards too, and bits taken from a longword buffer whose refill (`move #$10,ccr` +
  `roxr.l #1,dn`) rotates a marker bit in. A match copying from `offset` bytes above the write
  pointer, one byte at a time, repeats a run when the offset is below the length.
- **A checksum field doubles as a decoder self-test.** A correct decode fills the output exactly,
  returns the checksum register to 0 and leaves the stream pointer back at the header. Three
  independent invariants closing at once is strong enough to confirm a format *before* you ever
  emulate the original routine. It also gives the differential a *failure branch* to pin, using a
  disk's own damaged sectors — but see the trap below.
- **A packed length that must be a multiple of 4** is the tell that the stream is walked by
  longwords. On the 68000 an unaligned one is an address error, not a wrong answer.
- **A stored (uncompressed) form** can share the header shape with both lengths equal; detect it on
  `packed == unpacked` and refuse, rather than decoding noise. Its header is also a natural place
  for a game to park the palette its data is drawn with (16 words, each ≤ `$777`).

**The trap: "both sides refused it" is not "both sides took the same branch."** The original
routine has *one* failure branch, the checksum; a host reimplementation grows a dozen guards the
original does not have, because it must not read and write outside its buffers the way the 68000
happily does. On real damage those host guards fire **earlier**, so a differential that only
checks "the 68000 returned its failure status and my depacker raised" pins the original's branch
and *nothing at all* on the reimplementation's — deleting its checksum test outright leaves the
run green. Two things fix it, and both are cheap: make each refusal carry the **name of the guard**
that fired and assert that name per file, and, for whatever is then pinned nowhere, say so in the
harness (`KNOWINGLY UNPINNED`) and pin it with a synthetic case instead. The general rule: a
mutation test on the *reimplementation* is what tells you which side of a differential a green
row is actually holding.

## Building a `.PRG` (reverse direction: recompiling the reconstruction)

Once functions are reconstructed in C, you can cross-compile them back into a runnable
GEMDOS `.PRG` (`m68k-elf-gcc`, link at base 0 with `--emit-relocs`, `objcopy -O binary`,
then wrap with a header + reloc table); FMP's `atari/release/release.py` is the worked example. Two gotchas cost real
debugging time — both manifest as the program *seeming* to run but silently corrupting:

**`.bss` must abut TEXT+DATA (no alignment gap).** GEMDOS places BSS immediately at
`load_base + tlen + dlen` and zeroes `blen` bytes. If a BSS symbol has a large alignment
(e.g. a 256-byte-aligned screen buffer), the linker pushes `.bss` to a boundary *past* the
end of `.data`; `objcopy -O binary` does **not** emit that trailing gap, so on-target every
BSS address is off by the gap and stores land in the wrong place (classic silent
corruption). Fix: force text+data to the same boundary and drop per-symbol alignment inside
`.bss` (`. = ALIGN(256); .bss (NOLOAD) : SUBALIGN(1)`), and pad the emitted binary up to
`_bss_start` so `tlen` reaches where GEMDOS will put BSS.

**A returned file handle of `0` means the open silently failed — never a valid file.**
GEMDOS reserves the low handles: **0 = stdin (keyboard)**, 1 = stdout, 2 = aux, 3 = prn. A
successful `Fopen`/`Fcreate` returns a real handle (≥ 6; Hatari's GEMDOS-HD uses **64+**); a
*failed* open returns a **negative** error. So handle 0 is the tell-tale of a broken build,
not a missing file — and it's insidious: `Fread(0,…)` then reads the **keyboard** (blocks
forever under headless Hatari), and `Fwrite(0,…)` writes to **stdout** (silently discarded,
0-byte output files). If your loader "hangs in the decompressor" or writes empty dumps,
check the handle first (`hatari --trace gemdos`), then the ORDER of the trap wrappers in the entry
`.s`: the file-I/O wrappers (`Fopen`…`Fwrite`) placed **first**, right after `_start`, as in a known-good
layout. Control wrappers (`Super`/`Malloc`/`Crawio`) placed before them have made Hatari hand back handle 0.

Verify a build headlessly: run it under Hatari with a GEMDOS drive, have the shim dump a
framebuffer / result file to `C:`, read it back and diff against the host reconstruction
(FMP's smoke run, `projects/fmp/recreate/atari/splice/smoke.py`, works this way). See [`tos-os-calls.md`](tos-os-calls.md)
for the trap selectors and startup sequence to mirror.

## Building a bootable `.ST` (reverse direction: writing the volume back)

A GEMDOS drive is a host directory an emulator pretends is a disk; a real Atari needs the
filesystem. `tools/st_build.py` is the WRITE half of `st_extract.py` — stdlib only, 720 KB
double-sided FAT12, game-agnostic (what goes on the disk is the caller's, the filesystem is the
tool's), and pinned by `tools/test_st_floppy.py`, which builds an image and reads it back through
`st_extract.py`.

```bash
python3 tools/st_build.py OUT.ST --label NAME --auto build/GAME.PRG:GAME.PRG data.dat:DATA.DAT
```

Three properties it guarantees, each worth knowing whatever writes your image:

- **A boot sector TOS MOUNTS rather than EXECUTES.** TOS sums sector 0's 256 words as big-endian
  unsigned and **executes it from offset 0 when the sum is `$1234`**; anything else and the volume is
  merely mounted — which is what an AUTO-folder disk wants, since TOS's own loader runs the program
  and the boot sector's only remaining job is carrying the BPB. A DOS formatter knows nothing about
  that sum, so it can only ever produce a mountable disk by accident: 65,535 times in 65,536.
  `st_build.py` picks a serial that makes the sum come out wrong **on purpose** and then asserts it
  (`refuse_an_executable_boot_sector`).
- **A serial that differs per file list.** TOS detects a disk change partly from the boot sector's
  three serial bytes, so two disks a person swaps in and out of one drive must not carry the same
  three, or the second can be read through the first's cached directory. Deriving the serial from a
  digest of the contents satisfies both requirements at once (and the ~1-in-65,536 file list whose
  serial lands on the executable sum is simply rehashed).
- **A deterministic image.** The same file list builds the same bytes, so the sha256 the builder
  prints is comparable against the one read back off the physical floppy — **that diff is the only
  host-side check there is that the write took.**

A program that must start on its own goes in **`\AUTO\`** (`--auto`), not the root: TOS runs every
`\AUTO\*.PRG` on the boot drive before it puts up the desktop, and a disk that has to be
double-clicked needs a desktop, a mouse and a person. The geometry is 720 KB double-sided only — the
10- and 11-sector extended formats hold more, and are the formats a drive that is not the one they
were written on can fail to read. Its header keeps the BPB fields honestly split, and the split itself is the transferable part:

- **Measured** off real Atari volumes — `spc=2 res=1 nfats=2 ndirs=112 spf=5`.
- **Standard** for 720 KB double-sided, and not evidenced by single-sided volumes:
  `media=0xF9`, 9 sectors a track, **2 heads**.
- **Over-provisioned but legal**: `spf=5`, where the 711 clusters need only three sectors of FAT.
  Five is what TOS's own formatter writes; the spare two sectors per copy cost 2 KB and buy
  compatibility with anything that assumes the familiar number.

Keep that split rather than flattening it into "the BPB says" — it is the difference between a field
you can defend and one you copied.

Running the image is [`on-target-execution.md`](on-target-execution.md)'s business — its "Booting
from a FLOPPY image instead of a GEMDOS drive" bullet lists the three things that bite.

→ Next: [`m68k-disassembly.md`](m68k-disassembly.md) or [`ghidra-pipeline.md`](ghidra-pipeline.md).
