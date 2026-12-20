# The spliced FULL.PRG — a drop-in program running only the verified C

A drop-in `FULL.PRG`: the original's TEXT and DATA, byte for byte, except that every reachable function's
entry now jumps to its C, reconstructed and verified in [`../../src`](../../src) and compiled for the
68000. **No original function runs**: `reach.py` proves it on every build (below), and the build fails if
any original code is still reachable. Besides the `jmp`s, one original instruction still runs, outside any
function: the bare `rte` at `timer_a_idle_irq` ($24B00, which the C installs as the Timer A vector between
sounds). The original bytes stay in the file because every address in the program (the `n(a4)`
globals, the data tables, the entry points) is still the original's; only the code behind them changed.
[`../standalone`](../standalone) builds the program without them: the C, the data, and nothing of the
original's code.

```bash
cd projects/fmp/recreate
make splice                      # = make test: build/splice/FULL.PRG, then the spliced program vs the original
make splice-emblemes             # the emblem editor's C in EMBLEMES.TOS, the same way (FMP_SPLICE_TARGET=emblemes)
python3 atari/splice/reach.py    # the reachability report on its own (splice.py runs it too)
python3 atari/splice/smoke.py    # both programs in Hatari: boot, load a game, a computer turn (~10 min)
```

Needs `m68k-linux-gnu-gcc` / `-ld` (any GCC for m68k that targets `-mcpu=68000`) and, for the smoke,
Hatari. `make splice` is `make test` (the Makefile's `TARGET_TEST`); the smoke is not part of it.

## How the file is built (`splice.py`)

| | |
|---|---|
| TEXT | the original's, except six bytes at each spliced entry: `jmp <stub>` |
| DATA | the original's, then the C globals the header never declared ($2A8D4..$2BB50, now zeros), then the stubs and the compiled C from $2BB50 (`--gc-sections` from the stubs leaves the host-only functions out) |
| BSS | 0 (the original's 4 bytes are inside DATA now) |
| fixups | the original's 1,915 less any under a `jmp`, plus one per `jmp` and one per absolute longword in the C |

At 2026-12-05: 249,251 B (the original 110,812 B), 453 jumps, the stubs and C 0x1F650 bytes (128 KB),
fixups 1,915 -> 7,037.

- **Why DATA grows.** TEXT cannot grow without moving DATA, and every `n(a4)` in the program depends on
  where DATA is. The C globals the 4-byte BSS leaves out live at the bottom of the 0x2100 bytes crt0
  keeps for its stack (crt0 Mshrinks to basepage + TEXT + DATA + BSS + 0x2100, i.e. 0x2000 above the
  program's end). Declaring them as DATA gives the stack its 0x2000 bytes to itself again and gives the
  new code an address nothing else uses.
- **Why `-Os`.** At `-O2` the C outgrew the generators' scratch buffers at $50000 once it was loaded where
  `test_splice.py` loads it (0x25B9A bytes); `-Os` makes it 0x1F650, and the ST more free memory. GCC
  calls `memcpy` / `memset` at `-Os`, so `runtime.c` has them (a long at a time on even addresses), beside
  the 32-bit multiply and divide helpers libgcc's 68020 multilib cannot supply. `test_splice.py` refuses
  the whole run if the program ever reaches $50000 again.
- **Why `ALIGNMENT_FLAGS`** (`-fno-store-merging -fdisable-tree-bswap`). Without them GCC 16 joins byte loads
  and stores into word / long accesses at odd addresses, an address error on the ST that Musashi never raises
  ([`docs/gotchas.md`](../../../../../docs/gotchas.md), Alignment). `test_build_tools.py` checks that the flags keep a
  probe's bytes apart and scans the linked program. They cost about 0x3E0 bytes.
- **The original's addresses.** The C is native: its pointers are real addresses. The few addresses of the original
  it still names -- a routine's entry it hands out (`FMP_ENTRY`), a token it compares (`FMP_TOKEN`), the font
  (`FMP_DATA`) -- go through [`../../include/addrs.h`](../../include/addrs.h), which in this pinned build
  (`-DFMP_PINNED`) makes each one a reference to a symbol at 0 (`FMP_ADDR`). The link places the code at its Ghidra
  address, so every absolute longword in it is a Ghidra address, exactly like the original's own pointers, and
  becomes a GEMDOS fixup. The release build ([`../release/release.py`](../release/release.py)) turns each into a
  symbol of the C instead.
- **Pinned definitions** (`../../include/fmp_at.h`, the native C rewrite's data). The C defines a table or global by
  name, next to its code, with `FMP_AT(<address>)`; built with `-DFMP_PINNED`, each lands in a section
  `.fmp.at.<address>` that the link places AT that address, so the original's code and the C share it. Its bytes
  are already the original's there, so nothing is added to the file; `pinned_problems` refuses the build unless they
  are: every plain byte equal, every pointer one the original relocates to the same address, no original pointer
  left a plain number (`test_pinned.py` checks the check). The release build (`../release/`) leaves the macro out.
- **The stubs** (generated, `build/splice/stubs.S`), one per spliced entry, of four kinds:
  - *a function*: the original is a 16-bit-int C, a word argument takes 2 stack bytes, GCC gives every
    argument 4. The stub pushes the arguments widened (from the registers the catalog
    row's `regs` names, for register glue such as `human_turn_loop`'s d4/d5), calls the C and pops. It
    keeps d1/a0/a1 (`SAVED_SCRATCH`): an original function that never wrote one left it as its caller had
    it, and hand-written callers count on that. `callsites.py` refuses a splice where a caller reads a
    scratch register the ORIGINAL writes (an output the C does not produce);
  - *the start-up* (`_start`, `crt0`): the stack moved as the original crt0 moves it, a4 set, the shadow
    registers loaded (below), then the C `crt0`;
  - *an interrupt or trap handler* (catalog `irq=True`: the Timer A sample and music handlers, Timer C's
    handler and its TOS shim, the ACIA, swap_screens' trap #5): d0-d1/a0-a1 kept around the C, then `rte`,
    or a jump through the vector a handler chains to (`IRQ_CHAINS`).
- **The inherited registers** ([`../../include/regs.h`](../../include/regs.h)). The original compiler
  keeps d3-d7 across calls, and three reads in the original see a register their CALLER left: the
  overview's first redraw flag (d4), `sort_unit_list`'s end on an empty list (d5), the take-off marker's
  orientation (d6). `inherited.py` finds every such read (a byte-level taint over the original's code, to
  a fixpoint over the call graph; the reads its path-blind walk finds but the values never take are listed
  in `NEVER_INHERITED`, each with the reason). The C keeps a shadow of each register: readers take it,
  writers set it where the original sets the register and restore it on return. The start stub loads
  the shadows from the CPU (what TOS left at entry); the stub of a function that can reach a read loads
  the caller's registers and puts the shadows back after.
- **TOS calls** (`tos_trap.S`). A core's TOS call (`include/tos.h`) builds the call's word frame and
  `fmp_gemdos` / `fmp_xbios` push it and trap, saving d2/a2 (TOS may destroy them, GCC keeps values in
  them across a call). The original's own trap stubs are not used, so their save area at $2A60C is the one
  band `test_splice.py` leaves out; it compares the OS ledgers (events, Dosound, heap) instead.
- **The hardware** (`hw_target.c`, `sched_target.c`). The kit's hardware and YM2149 doors are the real
  stores and reads; a scheduled-write wait spins on the address itself (an interrupt really writes it).
- **Checked before writing:** each entry starts a `names.txt` function at least six bytes long (it need
  not open with `link a5`: hand-written leaves such as `hex_step` and `random16` do not) and no code
  outside the function branches into the six bytes the `jmp` overwrites (`callsites.entry_problems`); an
  original fixup under them is dropped (the bytes are dead, and it would corrupt the `jmp`'s operand); the code
  from the entry runs on through the six bytes (no `bra` / `rts` inside them, after which data may follow); the
  C's relocations are only `R_68K_32` (and PC-relative ones, which need nothing); every absolute longword
  points inside the program.
- **Checked after writing:** the new file is read back and compared with the original. Every byte
  outside the patched entries is unchanged, the globals' band is zero, and the fixup table is exactly the
  original's (less those under a `jmp`) plus the new ones. Then **`reach.py`**: from the program's entry
  and every code address the C hands out (an absolute longword in the C equal to a function entry: a
  vector it installs, a routine it Supexec's; `NOT_CODE` lists the data constants that merely equal
  one), it follows the original's calls, branches and switch tables. A patched entry stops the walk; any
  other function reached is original code that would run, and fails the build.

What is left unspliced is unreachable by that proof: register glue only original code called (the 32-bit
arithmetic, gprintf's digit helpers, `draw_char`, the Timer A setters, `crt0_set_a4`, `ikbd_send_byte`), the
three TOS trap stubs (the C traps through `tos_trap.S`) and `swap_screens` (four bytes; its C traps into the
spliced handler). The copy protection (`copy_protection_check_sv` and its body, the FDC glue) is not
reconstructed at all: game_main's C no longer calls it (`../../README.md`, "No copy protection"), so its original
bytes stay in the file, reached by nothing. (`reach.py` still follows an entry that is a bare `bra` / `jmp` to a
patched one, and `callsites.entry_problems` refuses any entry whose code stops inside the six bytes.)

To splice another function: give it its `Function(...)` line in `../../catalog.py` (original stack layout: `w` / `l`
per argument, `rest` for varargs words, `regs` / `outs` for register glue). `SPLICES`, `STUBBED` and `C_SOURCES` are
derived from the catalog; `splice=False` keeps a function's entry unpatched, but it still gets a stub (`STUBBED`: every
row), which nothing in the program jumps to and through which `test_splice.py` enters its C. A stub widens words in
d0, or in d1 when d0 holds an argument; a row with `outs` gets a buffer and a pointer to it as the C's last argument,
and the out registers are loaded from it after the call. **Every address
inside the program the C names must go through `include/addrs.h`** (`FMP_ENTRY`, `FMP_TOKEN`, `FMP_DATA`): a bare
number compiles to an absolute address with no relocation, which no check in `splice.py` can see.
`test_splice.py` catches it by loading both programs at $14000 instead of the Ghidra base.

## What verifies it

1. **`test_splice.py` (in `make splice` = `make test`).** The spliced program and the original, both loaded and
   relocated by the kit's loader at $14000 (not the Ghidra base, so a missed relocation points off) and
   both RUN on the Musashi 68000 core on the same inputs, for every catalog function and all of its cases: the
   original entered at its address, the spliced program at the same address (its jmp) or, for an unspliced row, at
   its stub. A register-glue row's arguments go in its registers (`regs`) on both. Memory, D0, the `outs` and the
   registers callers keep (d3-d7, a2-a6 and a4, seeded with sentinels; d2 is scratch to the original compiler) must
   agree -- each one the original itself leaves as seeded. This is
   where the `jmp`, the stubs, GCC's 68000 code and the fixups are tested. Checked by breaking them
   (2026-11-17): a stub reading a word 2 bytes off, a stub zeroing a4, and a constant left without
   `FMP_ADDR` each fail it.
   - **The doorbell.** The spliced C waits away from the original's instructions, so a case's scheduled
     writes (keyed on the original's wait PCs) would never come due. `sched_target.c` stores each wait
     site's original PC in `fmp_sched_doorbell` before every poll (a store nobody reads on the ST), and the
     oracle, told that address (`emu.run(doorbell=...)`), takes each store as an arrival at that PC: the
     schedule, the site counts and a case's stop reach the C.
   - **Shift 0.** A generator that settles its cases by running the original (`test/oracle_call.py`) on an
     image at the Ghidra addresses cannot move them to $14000: it yields nothing at a nonzero shift, and its
     cases run at the Ghidra base (losing only the bare-address check). Every function draws its own
     stream (its seed, `crc32` of the name), at the splice's shift where the generator can.
2. **`smoke.py` (Hatari, 1 MB, EmuTOS).** Boots each program from `AUTO\` on a GEMDOS drive, drive A: empty
   for the programs built from the C (the original's run has its `.stx` there, for its own copy check). It reads
   the entries back from RAM to prove which program ran, loads PROBLEM2, requires the computer players' buffers,
   times out the human turns so the computer plays, and requires a computer turn to run and hand back
   to a human. It watches the spliced functions' entries in the original run and their C functions in the spliced
   one (C calls C there: no original entry or stub runs). It also
   fails on any bus or address error outside the ROM.

The smoke does not compare the C's results between the two runs: emulator runs driven in wall-clock
time are not cycle-identical, and the game's random numbers follow the clock. Equal results on equal
inputs is `test_splice.py`'s claim.

## Limits

- **1 MB, EmuTOS.** Under EmuTOS a 512 KB machine runs out of memory in `game_main` with the ORIGINAL
  program too; the spliced one is 138 KB larger. Running on a real 520 ST needs an original TOS ROM.
- **Timing.** The C is not cycle-identical to the original. What depends on time is the interrupts'
  (the Timer A sample player, the music, the VBL waits).
- **EMBLEMES.TOS** is spliced the same way (`FMP_SPLICE_TARGET=emblemes`, `make splice-emblemes`): the editor's own C
  (`../../emblemes/catalog.py`) with the game's library C it reaches, the library's pinned data and named addresses
  moved to EMBLEMES.TOS's through `target.py`'s address map (a name both names.txt give it, else the same offset in a
  routine both share); one the map lacks fails the link. Original code still runs there (only the editor's rows are
  spliced), so `reach.py`'s proof is FULL.PRG's alone.
