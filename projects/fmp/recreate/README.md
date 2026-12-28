# Full Metal Planète — C reconstruction

The goal: readable C that rebuilds the same game, compiled for an ST or STE (68000). The original ran in 512 KB,
and by the figures so does the release program under TOS 1.04 (STATUS.md "Room on a 520 ST"); its extras want 1 MB.
Names come from `../names.txt`; each function's comment gives the original address it rebuilds.

## Build the game

The C in this repository compiles into a new, complete `FULL.PRG`. Building it needs nothing from the original program
and nothing from the reverse-engineering work: no Ghidra, no emulator, no game file, no test harness.

**You need** `make`, Python 3 and the 68000 cross compiler `m68k-linux-gnu-gcc` with its binutils, on Linux (or
Windows' WSL):

- Fedora: `dnf install make python3 gcc-m68k-linux-gnu binutils-m68k-linux-gnu`
- Debian or Ubuntu: `apt install make python3 gcc-m68k-linux-gnu binutils-m68k-linux-gnu`

The build calls the tools by that name (`m68k-linux-gnu-gcc`, `-ld`, `-objdump`); macOS has no package under it.

**Build**, from the repository's root:

```bash
cd projects/fmp/recreate
make release
```

The result is `build/release/FULL.PRG` (about 145 KB), an ordinary relocatable GEMDOS program.

### Which version to build

The same C builds the game with improvements or close to the original. Two compiler defines choose, and the build
scripts set them:

| Version | Build it with | Defines | Result |
|---|---|---|---|
| Improved: the original's bugs fixed, hard disk, quit to TOS, the STE's extras | `make release` | `FMP_STE` | `build/release/FULL.PRG` |
| Improved, without the STE's extras | `python3 atari/release/release.py --no-ste` | none | `build/release/FULL.PRG` too: the last one built |
| Close to the original: its behaviour, bugs included, without the copy protection | `python3 atari/standalone/standalone.py` | `FMP_PINNED` | `build/standalone/FULL.PRG` |

- **`FMP_PINNED`** keeps the original's behaviour and places the data at the original's addresses. It turns every fix off
  at once; there is no switch for a single one. "Fixes of the original" below lists them. Adding it to the release build
  does not work: this version has its own link (`atari/standalone/README.md`).
- **`FMP_STE`** adds the blitter, the DMA sound and the hardware scroll ("On an STE" below, `include/ste.h`).

Unlike the other two, the version close to the original needs the original game: its data file, `atari/standalone/data.S`,
is not in the repository. To write it once, put the game's files in `../bin/`, export `../listing.asm` with Ghidra
(`../run.sh`, then `../reapply.sh`), then run `python3 atari/splice/splice.py` and
`python3 atari/standalone/extract_data.py`.

### Play it

The new `FULL.PRG` replaces only the program: the pictures, sounds and maps it loads are the original disk's other
files. The disk image is on the game's [Atarimania page](https://www.atarimania.com/games/atari-st-games-full-metal-planete-9394);
the one used here is `Full Metal Planète - Infogrames.stx`. Unpack the disk's files, then put the new `FULL.PRG` in
their `AUTO` folder, in place of the original's. The copy protection is gone from the C, so any copy of the files
works: a plain disk, a folder.

With the Hatari emulator (`dnf install hatari` or `apt install hatari`), from the repository's root, the `.stx` in the
folder that holds the repository (the files go beside it, outside the repository):

```bash
python3 tools/stx_extract.py "../Full Metal Planète - Infogrames.stx" --to-st ../fmp.st   # the disk's sectors
python3 tools/st_extract.py ../fmp.st -o ../fmp-disk                                      # its files, AUTO/ included
cp projects/fmp/recreate/build/release/FULL.PRG ../fmp-disk/AUTO/FULL.PRG                # the new program
hatari --memsize 1 --tos-res low --monitor rgb --harddrive ../fmp-disk                    # boots it from C:\AUTO
```

`stx_extract.py` warns about cylinder 79 (CRC errors) and exits with status 1: that is the copy protection's track,
which holds no file; the image is written all the same. Give the emulator 1 MB (`--memsize 1`). EmuTOS, which the
distributions' Hatari packages use by default, is enough; a Hatari with no TOS of its own takes one with `--tos`.

**On a hard disk**, put the game's files in a folder of their own (`C:\FMP`, say) and `FULL.PRG` beside them or in a
folder under it (`C:\FMP\AUTO`, as the disk has it), then open `FULL.PRG` from the desktop. It looks for its files in the
folder it starts in, then in the one above; a missing file is named and the desktop comes back. Low or medium
resolution, a colour monitor, and 303 KB free beside the program. Saved games and emblems go in the
game's folder, with no disk asked for.

**On floppies**, copy the files to a double-sided 720 KB disk (they total about 640 KB; `EMBLEMES.TOS` is no longer
needed), the new `FULL.PRG` in `\AUTO\` to start with the machine, or in the root to open from the desktop. Saved games
and emblems go on a disk of their own, asked for as in the original.

**Quit** with the QUIT button of the main menu, or Esc, Undo or K there. In the players' set-up and in a game, Undo or K asks first (Y
for yes; any other key goes on with the game); in a computer's turn, it asks when that turn ends. The desktop
comes back as it was, as it does after the final scores. Started from the root's `AUTO` folder, the machine goes on booting.

Checked in Hatari under EmuTOS with 1 MB (`python3 atari/splice/smoke.py --side release`, which needs the game's
files in `../bin/`). A real floppy and an Atari TOS ROM are still untested (see "On target" below). It needs
303 KB free in one block beside itself, and says so on less.

**On an STE** the same program uses the STE's DMA sound and its blitter: each feature it finds at start-up is on, and
three keys switch them while playing (the screen's colour 0 flashes green for on, red for off):

| key | switches |
|---|---|
| V | the blitter: the screen copies and the large shifted sprites (where it measured faster than the 68000) |
| C | DMA sound: the samples and the music played by the DMA instead of a 15,360 Hz interrupt |
| X | both: all off when all are on, else all on |

On a plain ST nothing is found and the keys are the game's (which ignores them); in a name field they type letters.
`release.py --no-ste` builds without any of it (no ste_ code linked). Checked in Hatari by
`python3 atari/release/ste_check.py` (include/ste.h, STATUS.md "The STE's DMA sound"); the blitter's drawing by
`python3 atari/release/blit_check.py` (byte for byte against the 68000's, and its benchmark), `blit_bench.py` times it.

**The map scrolls about twice as fast** in the release program, on any machine with 192 KB free in one block: the
board's terrain is kept drawn around the view, and a scroll step draws only the strip it uncovers (src/map_buffer.c,
STATUS.md "The terrain buffer"). Checked in Hatari against the full redraw by
`python3 atari/release/scroll_check.py [--machine ste]`; its portable C on the host by
`atari/release/test_map_buffer_host.py` (in `make test`).

**The map slides** a hex step in two in-between frames on an STE with the blitter, at any pixel (src/smooth_scroll.c,
STATUS.md "The smooth scroll"); on an ST (or the blitter off) it jumps a hex, as the original (step 2d). Checked by `scroll_check.py` (the frames at
a step's ends against the plain views) and `blit_check.py` (the blitter's shifted window against C).
Both need about 0.75 MB: on a 512 KB machine the buffer is never taken and the scroll is the full redraw.
On an STE the board glides instead (src/playfield.c, STATUS.md "The STE's hardware scroll"): the video's fine scroll
moves the display every VBL while the game draws the next picture, two hexes ahead; 135 KB of pictures, taken at the
first glide, and a terrain buffer 64 KB taller, taken at the game's start, else the slide.
`python3 atari/release/frame_bench.py [original:st release:ste ...]` measures the human turn's frame and the edge
scroll's VBLs a hex, the release build's on ST and STE by default (STATUS.md "The STE's hardware scroll").
`python3 atari/release/tide_bench.py [original:st release:ste ...]` measures the tide's dissolve against its sound,
which the release build's dissolve now follows (STATUS.md "The STE's hardware scroll", step 2c).
`python3 atari/release/landing_check.py [ste|st]` plays a new game to round 1's landing and screenshots its edge
scroll (STATUS.md "The STE's hardware scroll", phase 4).
`python3 atari/release/memory_check.py` measures on a 1 MB machine what the program holds, and sets it against a
520 ST (STATUS.md "Memory on a 512 KB machine"). `python3 atari/release/tight.py intro`, or with another check's name and
arguments in the place of `intro`, runs the game in just the memory a 520 ST leaves it (STATUS.md "Room on a 520 ST").

## How a function is verified

This part, and everything below it, is the reconstruction's own work: checking the C against the original. Unlike the
build, it needs the original game's 36 files in `projects/fmp/bin/`, `FULL.PRG` beside the others, and the test
environment (`make venv`: pytest). From the repository's root, with `../fmp.st` made as in "Play it":

```bash
python3 tools/st_extract.py ../fmp.st -o projects/fmp/bin
mv projects/fmp/bin/AUTO/FULL.PRG projects/fmp/bin/ && rmdir projects/fmp/bin/AUTO
cd projects/fmp/recreate && make venv && make test
```

The shared differential harness (`tools/recreate_kit`, documented in its README) loads `../bin/FULL.PRG` into a flat 1 MB image at `0x10000`
(so image addresses are Ghidra addresses), runs the ORIGINAL routine under the Musashi 68000 core and
the reconstruction's C on a copy of the same image, and diffs the two: every byte of memory, the
returned registers, and the off-image OS/hardware event streams. It verified the C as a host library until batch
128, when the native C began reading pinned globals the host library cannot share with that image; the oracle and the
generators still run there.

`make test` verifies the C as the ST runs it: the spliced program (the C cross-compiled for the 68000 and linked into
the original, [`atari/splice/`](atari/splice/README.md)) against the original, both on Musashi, every catalog
function's cases. A function is verified when they are green there. The native rewrite (STATUS.md) needs it: plain C
data cannot share the original's image on a 64-bit little-endian host.

```bash
cd projects/fmp/recreate
make venv        # once: .venv with pytest (requirements.txt)
make test        # = make splice: build/splice/FULL.PRG, then every function's cases on it and on the original;
                 # then make splice-emblemes, the same for the emblem editor's C in EMBLEMES.TOS
make batch-emblemes ARGS="src/emblem.c:fn_a,fn_b"   # the editor's batch loop: make test, then those functions'
                 # mutants spliced into EMBLEMES.TOS (name include/emblem.h to make mutate too: STATUS.md)
make progress    # from another terminal: what a running make test is doing (each item's cases, an estimate)
make calibrate   # a fresh checkout, before its first make test: three cases per function measure what each costs, so
                 # the full run splits the slow functions into ~90 s items across every core
make profile     # every passing case's 68000 cycles, original against the C: build/profile/report.txt, ranked
```

Each function's generated cases are kept in `build/cases/` (the kit's case cache, `project.toml` `case_cache`),
keyed by a fingerprint of the generators, the program and the oracle: an edit to any of them draws afresh, and
deleting the folder forces it.

The first `make test` (or `make oracle`) builds the shared `liboracle.so` from Musashi in
`tools/recreate_kit/oracle/musashi/` (gitignored, upstream `313ebf1`, 2026-03-08).

### Adding a function

1. Write the C in `src/<module>.c` (prototype in `include/`), its data pinned with `FMP_AT` (below).
2. Add a `Function(...)` line to `catalog.py`: entry, the original's stack layout (`w`/`l`/`rest`),
   result width, source file.
3. Add a generator (a batch's go in `test/gen_batchNN.py`) with `@case("name")` from
   `recreate_kit.batch.cases`, usually starting from `world.world(rng, shift)`. The catalog suite
   (`atari/splice/test_splice.py`, `make test`) then runs the C against the original on its cases.
4. `make splice` puts it in the spliced FULL.PRG. It refuses a function whose callers read registers
   GCC code does not keep (`atari/splice/callsites.py`); mark such a one `splice=False`: it keeps a stub nothing
   jumps to, and `make test` enters its C through that.
5. `make batch ARGS="src/<module>.c:name,other"` runs the batch's checks in one go: the STATUS.md table
   (`make status`), `make test`, and a mutation test of those functions' bodies (`make mutate`: each mutant
   built as a splice and judged by `test_splice.py`, project.toml `[batch.target]`); add `--smoke` for the Hatari run.

### Writing the C

- The C is native: real pointers, and the program's data as C definitions next to the code that uses them. Each is
  PINNED at its original address with `FMP_AT(0x...)` (`include/fmp_at.h`): the splice links it there and checks its
  initial bytes against the original's, so the original's code and the C share every global while the tests run.
  Words and pointers are the 68000's, big endian; `machine.h`'s `be16`/`be32`/`wr16`/`wr32` read the odd ones.
- No address of the original in the C: offsets and sizes are named in `include/` (`fmp.h` and the module headers),
  and what the program hands out by address goes through `include/addrs.h` -- a routine's entry (`FMP_ENTRY`, its
  splice stub in the release build), a compared token (`FMP_TOKEN`), the font (`FMP_DATA`). `FMP_ADDR` exists only in
  the pinned build, so the release build refuses any other use.
- Low memory (the vectors, the TOS variables) is read from `LOW_MEMORY` (`tos.h`), TOS through `tos.c`'s typed
  bindings, a pointer as the 32-bit address TOS takes with `ADDRESS_OF` (`world_state.h`).
- A wait on a byte an interrupt writes goes through the kit's scheduled-write waits (`sched.h`) with the original's
  wait site, so `test_splice.py` can schedule the interrupt's store; `sched_target.c` spins on the real byte on the ST.
- GCC must not join byte accesses at odd addresses into word or long ones (an address error on a 68000): the build's
  ALIGNMENT_FLAGS (`atari/splice/README.md`).

## Layout

| Path | What |
|---|---|
| `src/`, `include/` | the C, compiled for the 68000 only (the kit's host library, `build/libfmp.so`, holds the kit's sources alone) |
| `atari/release/` | the release FULL.PRG: the C linked as an ordinary program, no address of the original (`release.py`; `test_release.py`, its build and its font checked in `make test`; `emblem_cancel.py` and `editor_check.py`, the fixes' Hatari checks (the second: the in-process emblem editor against the original's two programs); `test_fixes_host.py` with `host/`, the fixes checked on the host (each fixed function cut out and run as the release and as the original), in `make test`; `test_ai_plans.py` with `ai_plans_target.c`, the computer's planners with their shortcuts against the exhaustive ones on the 68000 emulator, in `make test`; `ste_check.py`, `blit_check.py`, `blit_bench.py`, the STE's; `scroll_check.py`, the terrain buffer's and the smooth scroll's; `memory_check.py`, the memory they leave; `disk_check.py`, the saves on each medium; `desktop_check.py` with `launcher.S`, the start from the desktop and the exit) |
| `atari/standalone/` | the standalone FULL.PRG, from the C and the program's data alone: build (`standalone.py`), the data (`data.S`, not committed: written by `extract_data.py` from `bin/`), checks against the splice (`test_standalone.py`) |
| `atari/splice/` | the spliced FULL.PRG: build (`splice.py`), the inherited-register analysis (`inherited.py`), the proof no original code runs (`reach.py`), Musashi check (`test_splice.py`), Hatari smoke (`smoke.py`) |
| `test/test_*.py` | the catalog's and the oracle patch's checks |
| `catalog.py` | every reconstructed function: entry, the original's stack layout, result width, source (rows: the kit's `batch/schema.py`). `splice.py`, the catalog suite and `atari/splice/test_splice.py` all read it |
| `test/gen_*.py`, `test/world.py` | a case generator per catalog function (`@case`), and a random but consistent game state to build cases from |
| `project.toml`, `test/conftest.py`, `test/harness.py` | the binding to the kit (`[batch]`: the catalog suite's facts) |
| `emblemes/` | the emblem editor's own: `project.toml`, `catalog.py` (rows at EMBLEMES.TOS's addresses; the C in `src/emblem.c`), `test/gen_*.py`. `make splice-emblemes` splices the C into EMBLEMES.TOS (`atari/splice/target.py`: the program profiles, the address map) and runs it beside the original |
| `STATUS.md` | per-function state: what is reconstructed and what has verified it |
| `GOTCHAS.md` | the FMP instances (batches, functions, addresses) behind the generic rules in `docs/gotchas.md` |

## No copy protection

The original's game_main Supexec's a floppy check and, on a copy of the disk, clears the computer players'
buffers. The reconstruction leaves it out (removed 2026-12-06), so the programs built from the C run from any
disk. The original the tests run as the oracle skips the same slice ([`oracle_patches.py`](oracle_patches.py),
applied by `test/harness.py` and `atari/splice/test_splice.py`), so game_main is still verified against it.

## Fixes of the original (release build only)

The pinned builds (the splice and the standalone program) keep the original's behaviour, bugs included: the
differential compares them with it. The release build fixes a bug of the original when it is behind `#ifndef FMP_PINNED`,
says so where it is fixed, and has a Hatari check that fails without the fix:

- **Saving on a hard disk** (src/dialogs.c, prompt_save_disk; src/emblem.c): before a save the original asks for the
  save disk until the game disk is gone, which on a hard disk is never. The release asks for no disk when it runs from
  C: or up, where the saves go in the game's folder; on floppies the swaps are the original's.
- **Loading cancelled** (src/disk.c, choose_saved_game; src/menu.c): the original started the game before it asked for
  the saved one, and asked again after a cancel, for ever. The release asks from the menu, and a cancel goes back to it.
- **A full disk** (src/disk.c, transfer_game_file; src/emblem.c, save_whole_file): a save that did not fit was called
  saved, and a file cut short loaded. The release shows WRITE ERROR, deleting what was written, or READ ERROR. Saving over
  a file still replaces it first: a failed save loses the old one.
- **A folder of more than 230 saves** (src/files.c, list_save_files) was listed past the end of its memory; the release
  lists the first 229. The first three: `python3 atari/release/disk_check.py` (a hard disk as a folder
  and as a disk image, floppies swapped and write-protected); the last two: `test_fixes_host.py`.
- **No way out** (src/desktop.c): the original ended by halting the machine after the scores, asked for ever for a disk
  that a hard disk never brings, and left the keyboard's reset command half sent when it let go of it (src/ikbd.c,
  ikbd_remove_sv). The release starts from the desktop and goes back to it ("Quit" above), and a disk error is the
  game's own message, not the desktop's alert. Checked by `python3 atari/release/desktop_check.py`.
- **The M key** (src/ikbd.c, scancode_remap_table): on a QWERTY keyboard the original took the comma's key for M, so M
  opened no tide forecast and could not be typed in a name. Checked on the host by `test_fixes_host.py`.
- **The emblem dialog's freeze** (src/setup.c, player_setup_screen): cancelling the emblem file selector on the set-up
  screen copied a never-filled buffer's sprite, sized by whatever memory held, over the program; the screen froze with
  a piece of the dialog left and the pointer gone. The buffer is now cleared when allocated.
  Checked by `python3 atari/release/emblem_cancel.py`.
- **Emblem files trusted whole** (src/files.c, load_emblem_bank; src/emblem.c, load_emblem): the set-up screen and the
  editor read a chosen *.EMB file whole into a fixed block and then trusted its header (the sprite's offset, width and
  height size every later pixel access and copy), so a longer file, or one of the right length with a wrong header,
  wrote past the block -- some 64 KB over the program for a 127 x 127 header. A file is now read only when it fits and
  kept only when it is an emblem as the game and the editor make them, else READ ERROR. Checked by the third boot of
  `emblem_cancel.py` and the BAD FILES run of `editor_check.py`.
- **load_file** (src/platform.c): the size was Fseek's answer cut to a word and sign-extended (a file of 32 KB or more
  sized wrong); a failed Fseek sized the read, a failed Malloc read the file over low memory, a failed read left the
  file open. The release keeps the whole long and returns 0 on each failure. Checked on the host by
  `atari/release/test_fixes_host.py` (in `make test`).
- **32-row emblem files** (src/files.c): an emblem 32 rows high ran two bytes into the next set-up slot and lost its
  bottom row to the name the editor saves after it. Every emblem the game and the editor make is 31 rows; the release
  refuses 32 (READ ERROR). Checked on the host by `test_fixes_host.py`.
- **The emblem editor's fill** (include/emblem.h, src/emblem.c flood_fill): it reached one column and one row past the
  21 x 25 grid, colouring pixels the grid never shows but the game's emblem does; and its 50-seed list overflowed into
  its own count on a busy pattern, so a fill skipped or repeated seeds and left parts of a region unfilled. The
  release stops at the grid and has room for every seed. Checked on the host by `test_fixes_host.py`.
- **A computer player owning all four astronefs** (src/ai_tactics.c, ai_return_to_astronefs): the list of hexes around
  its astronefs held 48 entries, three astronefs' rings of 15; a fourth overran the frame and its return address. With
  no astronef listed, it tested a word nothing wrote. The release has room for four and starts the list empty.
  Checked on the host by `test_fixes_host.py` (the stack protector catches the original's overrun).
- **A number too wide for its digits** (src/text.c, pen_number): its first digit was drawn as a character past '9',
  and one that wrapped to NUL wrote a '0' into the byte before the digit buffer. The release shows the field's largest
  (999, 99999, 999999). Checked on the host by `test_fixes_host.py`.
- **A computer player stuck boarding** (src/ai_tactics.c, ai_return_to_astronefs): a load the astronef refuses spends
  no point, the unit stays beside it at cost 0 and was chosen again, for ever -- the game hung on the computer's turn.
  The release ends the boarding when a round spends nothing. Checked on the host by `test_fixes_host.py`.
- **A key lost after an arrow key's release** (src/ikbd.c, ikbd_read_byte): the overrun test read a status a scancode
  had replaced -- an arrow key's release leaves bit 5 set -- so the data port was read again and the next byte (a key,
  a mouse packet's) lost. The release tests the status it read. Checked on the host by `test_fixes_host.py`.
- **The overview drawn twice** (src/overview.c, overview_screen): its first pass took whatever its caller left in a
  register as its redraw flag -- a second full draw and a wait for a release, from the second player on. The release
  starts it clear. Checked on the host by `test_fixes_host.py`.
- **Text glitches** (src/text.c, draw_char): a character passed with a high byte drew a glyph 2 KB further on, and one
  crossing the top clip row showed other bytes below it. The release takes the low byte and keeps the glyph's rows.
  Checked on the host by `test_fixes_host.py`.
- **The file selector's paging and F10** (src/files.c, file_selector): page down stepped onto an empty page past the
  last; an empty row cleared the pick while the field still showed its name, so OK did nothing; F10's relist kept the
  pick, so OK returned a slot past the new list. The release stops at the last page, keeps the pick on an empty row,
  and clears it on F10. Checked by the PAGING and RELIST runs of `editor_check.py`.
- **The capture rules** (src/board_setup.c, src/combat.c, src/ai_turn.c, src/game.c): a capture needs two units, but
  one unit counted twice at the board's edge (an off-board direction re-tested the previous neighbour) and beside both
  hexes of a barge (a duplicate test read the wrong entry); an astronef could be captured from the board's far edge
  (steps off the board wrapped to another column); a computer astronef's facing read off the board or took ore for a
  turret; after a capture the other players' stuck flags were not refreshed. The step test under them all
  (src/hex.c, hex_step_on_board) refused the real hex straight below an even column's row 22 and let four kinds of
  step onto the bottom half hexes through. Checked on the host by `test_fixes_host.py`.
- **The emblem editor, in-process** (src/emblem.c, emblem_editor; src/menu.c): the release's menu runs the editor as a
  function on the game's own set-up, where the original Pexecs EMBLEMES.TOS (no child program, no EMBLEMES.TOS needed
  on the disk). The editor's C is the one verified against EMBLEMES.TOS; around it the release waits for the key or
  click that picked the editor to be let go (in the original a held F4 or click could open the load dialog, and its
  menu, whose driver never saw the key-up the child's driver took, re-opened the editor on return), waits again for
  the input that left it (the editor's quit button lies over the menu's first button: a click still down when the
  menu's loop starts would start the intro and a new game -- in-process, the original's stale key would come back
  this way), and hands the
  game its back screen back (EMBLEMES.TOS's restore is unreachable), and returns to the menu at once if fmpalet.pak,
  emblemes.spr or dir.spr is missing (under Pexec only the child died). Checked against the original's two programs by
  `python3 atari/release/editor_check.py` (draw, fill, undo, name, save, load, quit: the same screens and file).

## On target (Hatari)

**The spliced FULL.PRG** ([`atari/splice/`](atari/splice/README.md), `make splice`) is the verified build:
the original program with every verified function replaced by its C, cross-compiled with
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

**The release FULL.PRG** ([`atari/release/release.py`](atari/release/release.py), `make release`) is the program
these builds verified, linked as an ordinary GEMDOS program: the same C and target files (and the few stubs the
program itself names) compiled without
`-DFMP_PINNED`, so no definition sits at an original address and the C holds no address of the original
(`include/addrs.h`); the font is the C's own too (`include/text_font.h`, checked against the original's by
`test_release.py`), so it builds with no file of the original.
The sources' assembly is joined in one file, which makes most calls short (`atari/release/merge.py`).
It loads and runs wherever TOS puts it, and is checked in Hatari by the same smoke
(`--side release`).

The smoke's run of the original (`--side original`, part of the default `both`) still needs the original
disk for the original's own check: the `.stx` in the folder that holds `st-recreate/`. Under EmuTOS a 512 KB
machine runs out of memory in `game_main` before the game starts (the original program too), so every Hatari
run here uses 1 MB; the release refuses a 512 KB one there, and tight.py gives it a 520 ST's room under TOS 1.04 instead.
