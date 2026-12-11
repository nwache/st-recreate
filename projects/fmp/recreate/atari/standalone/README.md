# The standalone FULL.PRG — the program built from the C alone

`FULL.PRG` compiled and linked from the reconstructed C ([`../../src`](../../src)) and the program's data,
with no byte of the original's code in it and no read of the original file. The game's other files (the
`.PAK` pictures, the sounds, the problems, `EMBLEMES.TOS`) stay as they are on the disk; this replaces the
executable.

```bash
cd projects/fmp/recreate
python3 atari/standalone/standalone.py    # build/standalone/FULL.PRG: needs only m68k-linux-gnu-gcc / -ld
make standalone                           # ...and the checks below (needs the original, to compare with)
python3 atari/splice/smoke.py --side standalone   # Hatari: boot, load a game, a computer turn (~5 min)
```

## What goes in

| | |
|---|---|
| the C | every catalog source, plus the splice's target files (`runtime.c`, `sched_target.c`, `hw_target.c`, `tos_trap.S`) and its generated stubs: the same objects the splice links, compiled with the same flags |
| `data.S` | the program's data: strings, the font, the graphics and sound tables, the cursor shapes, the DATA segment. Not committed (the original's bytes): written once by `extract_data.py` from `bin/` |
| `shadowed.txt` | which stubs load the inherited registers' shadows (`include/regs.h`): `inherited.py`'s analysis of the original, committed; written with `data.S` |

`extract_data.py` keeps a "not code" block of Ghidra's listing (or the DATA segment) from the lowest
address anything refers to: the compiled C (its relocations against `fmp_ghidra_zero`) or a pointer in data
already kept. It leaves out what nothing refers to: the switch tables of the original's own code, fragments
of unreachable code Ghidra could not disassemble (a `bra.w` at $10136, an epilogue before "icone"), and the
jump table at the head of DATA. 11,798 bytes are kept (2026-12-06, without the copy protection's signature and
sector buffer), out of 14,560 in the candidate blocks.

## The layout (`standalone.py`)

This is a pinned build (`-DFMP_PINNED`, the splice's objects): the C's definitions sit at the original's addresses
(`include/fmp_at.h`) and the few original addresses it names go through `FMP_ADDR`
([`../../include/addrs.h`](../../include/addrs.h)): Ghidra addresses, relocated against a symbol at 0. So the link
keeps the original's address map
as a window from $10000 to $2BB50 and puts in it only what is not the original's code:

| | |
|---|---|
| data | each block of `data.S` at its own address |
| entries | at each of the 452 spliced functions' entries, `jmp <stub>`: the addresses the C hands out (vectors it installs, routines it Supexec's) and the ones `test_splice.py` enters by |
| own code | an `rte` at `timer_a_idle_irq` ($24B00, the Timer A vector between sounds) |
| sinks | the 58 bytes the original writes into its own self-modifying code (`draw_line`'s plotting loops, `draw_hline`'s and `fill_rect`'s branch displacements; `splice.SELF_MODIFIED`): zeros, read and written by nothing since the C stopped writing them (batch 137) |
| fill | below $28E70 (the original's TEXT) the word ILLEGAL ($4AFC), which traps anything that jumps there; from $28E70 (DATA, BSS, the undeclared globals) zeros |

The stubs and the compiled C follow from $2BB50, linked in the splice's order, so they are the same bytes at
the same addresses as in the spliced program. Building also checks every address the C or the data holds
against the window (`check_references`): data, an entry, a sink, or one of `TOKENS` (an address compared,
never followed: the IKBD handler table's entries, the halt's PC the C rings for the harness). Anything else
fails the build, and so does an overlap between two pieces of the window (the linker cannot move backwards).

At 2026-12-05: 247,575 B (the original 110,812 B, the splice 249,251 B), 5,181 fixups. The window costs the
memory the original's code took; packing the C into its holes would save most of the 90 KB of fill, and is
not done.

## What verifies it

1. **`test_standalone.py`.** The objects other than the window's are byte for byte the splice's. The program
   is byte for byte the spliced FULL.PRG wherever the window keeps something, and fill everywhere else, with
   the splice's fixups less those in what was taken out. Every data block lies inside one of the listing's
   "not code" blocks. `standalone.py` builds the same bytes with an audit hook that refuses to open
   `bin/` (the original and the disk's files), `names.txt`, `listing.asm` and `decomp.c`. `data.S` and
   `shadowed.txt` are what `extract_data.py` would write now.
2. **`test_splice.py` on the standalone program** (`FMP_SPLICE_PROGRAM=standalone`, in `make standalone`).
   Every spliced function's cases against the original on Musashi, entered at the original addresses as for
   the splice. Every byte taken out is ILLEGAL or zero here, so a C that read one diverges and a jump into one
   traps; no run may write one (the sinks aside, which the original writes and the comparison leaves out).
3. **`smoke.py --side standalone`** (Hatari, EmuTOS, 1 MB). The same script as the spliced program's: boot
   from `AUTO\` with drive A: empty, PROBLEM2, a computer turn and back to a human. It
   also reads back bytes of the original's code area and requires the fill there.

What the checks cannot see: a block is kept from the lowest address the C *holds*, and `check_references`
judges the address held, not the bytes read from it. A C path that read below a table's base, or back from an
end pointer, into bytes left out would read fill; only a `test_splice.py` case that reaches that path shows it.
Likewise a `TOKENS` address is exempt because the C only compares it; nothing but the cases and the smoke would
notice a C that came to jump through one. And both comparisons leave the sinks out: only the original's own code,
which no longer runs, wrote or read them.

## Limits

The spliced program's ([`../splice/README.md`](../splice/README.md)): 1 MB under EmuTOS, not cycle-identical
to the original, `EMBLEMES.TOS` not reconstructed (it is one of the disk's files, run unchanged by the menu).
