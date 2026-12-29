# Full Metal Planète (Infogrames / HiTEC Software, 1989)

Avec cette reconstruction en C je voulais rendre hommage aux développeurs de ce jeu qui a occupé de nombreuses après-midi de ma jeune adolescence. Encore merci !

With this reconstruction in C I wanted to pay tribute to the developers of this game, which filled many afternoons of my early teens. Thank you again!

Reverse-engineering in progress: every function of `FULL.PRG` is named (482; `# ctx` marks a name
inferred from context, not a full body read), split into 39 source modules (`modules.txt`).

I've added a few enhancements to the original:

- STE optimisations for audio and video
- it can be installed on and run from a hard drive

## One application, two executables

Both belong to this project:

| Binary | Role | State |
|---|---|---|
| `AUTO\FULL.PRG` (110,812 bytes) | the game; auto-runs at boot | named, reconstructed (below) |
| `EMBLEMES.TOS` (22,588 bytes) | the emblem editor, started from the main menu: players draw a 21x25 emblem (wide x high) in a zoomed grid (pen, flood fill, undo) and save it as `*.EMB` | all named in `emblemes/` (below) |

`FULL.PRG` launches `EMBLEMES.TOS` as a child from the main menu (case 3):
`run_emblemes` (`0x1192a`) calls `set_trap6_vector`, then
`Pexec(0, "emblemes.tos", A4-0x7f79, A4-0x7f7a)` through `gemdos_trap`. The rebuilt release `FULL.PRG` runs the
editor in-process instead (`recreate/src/emblem.c`, `emblem_editor`; `recreate/README.md`, "Fixes of the original").

The editor is part of this project, in **`emblemes/`**. It is a second load image with its own
addresses, so it is a second program, `EMBLEMES.TOS`, in the same Ghidra project (`ghidra_proj/`,
beside `FULL.PRG`), with its own names file and exports:

| `emblemes/` | What |
|---|---|
| `run.sh` | the import and analysis (once; re-running wipes the program's names). Same toolchain as `FULL.PRG`: small-model C, a4 pinned at `0x1cca2` (its crt0's `lea`) |
| `reapply.sh` | `names.txt` applied, `decomp.c` and `listing.asm` exported here (both ignored by git, as `FULL.PRG`'s) |
| `names.txt` | the editor's names, in Ghidra addresses of its own image (offset + `0x10000`) |

The code the two programs share (the TOS bindings, the IKBD and mouse driver, the screens,
sprites, text and file layers, the `.PAK` loader, crt0) is named once for `FULL.PRG` and carried
over by `tools/port_names.py` (`fn`/`var` only; `# ctx` where a name is inferred through a pointer):
```bash
python3 tools/port_names.py projects/fmp/bin/FULL.PRG projects/fmp/names.txt projects/fmp/decomp.c \
    projects/fmp/bin/EMBLEMES.TOS projects/fmp/emblemes/names.txt --shared
```
State (2026-12-19): every function is named, 198 in all (`_start` from the loader). The analysis found 125; the ported `fn` lines
create those it had missed (159). 112 matched `FULL.PRG`'s byte for byte (190 names with the globals they reach).
The rest was read from the bodies:
- **The editor's own code:** the command loop (`editor_loop`) and its 13 buttons (`editor_buttons`: load, save,
  the palette, pen and fill tools, the zoomed grid, the stock emblems, undo, clear, the name), the grid's pixels,
  the scan-line `flood_fill`, the `*.EMB` load and save, and the disk prompts.
- **Library code laid out apart from `FULL.PRG`'s, under its names:** the file selector, the text fields and the
  font fix-up (other a4 offsets), the message bar (its arguments copied into registers), the IKBD packet handlers
  (functions of their own here; code inside `ikbd_read_byte` in `FULL.PRG`'s listing).
- **Code the analysis did not reach:** the file selector's button cases (`code` lines, as in `FULL.PRG`) and
  `strip_extension`, which they call; two routines nothing calls (as in `FULL.PRG`); and 36 TOS bindings that
  `FULL.PRG`'s link left out. Where a body stopped short, a `code` line resumes it (`docs/ghidra-pipeline.md`).

`tools/compare_routines.py bin/FULL.PRG listing.asm 0x30e6e bin/EMBLEMES.TOS emblemes/listing.asm 0x1cca2` compares
the routines the two programs share by name: equal bytes, or bytes that differ only in addresses that pair one to one
(the merge's step 1, `recreate/STATUS.md`, "The emblem editor in FULL.PRG").

One quirk of the original: the flood fill's bounds reach one column and one row past the 21 x 25 grid, so a fill
can colour pixels the grid never shows (`flood_fill_emblem`'s comment).

## Findings so far

- **C runtime with trap stubs.** Every OS call goes through `gemdos_trap` / `bios_trap` /
  `xbios_trap` (`0x27a10` / `0x27a38` / `0x27a60` in `FULL.PRG`): save A1, A2 and the return
  address in globals, trap, restore. The caller pushes the function number. One-line wrappers
  (`gemdos_fopen`, `xbios_setscreen`, …) sit on top; the file calls exist twice (`*_alt`), the
  first set taking Unix argument order (`handle, buf, count`).
- **Amiga port glue.** `dos_open` / `dos_close` / `dos_read` / `dos_write` (`0x28ba8`…) emulate
  AmigaDOS: `Open` takes `MODE_OLDFILE` (1005) / `MODE_NEWFILE` (1006) and returns the GEMDOS
  handle + 1, so 0 means failure. The ST version was very likely ported from the Amiga one.

- **Small-model C, no relayout.** Globals are `n(a4)`. The crt0 moves nothing (BSS is 4 bytes)
  and parks a4 at DATA + `0x7ffe` (`0x30e6e` in `FULL.PRG`, `0x1cca2` in `EMBLEMES.TOS`); `run.sh`
  pins it with `SetRegisterValue.java`, so globals decompile as `DAT_<address>`.
- **Startup.** `crt0` → `main` (`0x1013a`): `hide_text_cursor`, `disable_keyclick_sv`,
  `init_screens` (two buffers flipped by a TRAP #5 handler, `swap_screens`), `ikbd_install_mode3`
  (own ACIA interrupt + VBL routine), `install_timer_c` (200 Hz hook), `init_mouse_cursor`,
  `fixup_font_glyphs`, `load_cadre`, then `main_menu` — F1–F6, keypad 1–6 or a click on
  `main_menu_buttons`.
- **Keyboard-layout handover.** `detect_keyboard_layout` sets `keyboard_remap` unless the keyboard is
  AZERTY. Before the `Pexec`, `set_trap6_vector` parks that flag in the TRAP #6 vector, and
  `EMBLEMES.TOS` reads it back with `Setexc(0x26, -1)` (`read_keyboard_remap`).
- **Game structure.** `start_game` → `game_main` (`0x10a6e`): load `dir.spr`, allocate buffers for
  players 1–4, then the 25-turn loop on `turn_number` — `turn_landing` (1), `turn_deployment` (2),
  `play_turn` for 3–25 with `turn21_take_off_decision` able to end the game at 21 — and
  `end_of_game`. Menu option 4 (`loading_saved_game`) asks for the save-game disk, loads, and resumes
  at the saved turn. Every step branches on `player_is_computer`.
- **Copy protection.** `copy_protection_check_sv` (`0x260a8`, via Supexec from `game_main`) drives
  the floppy controller directly; on failure `game_main` silently clears the per-player buffer
  pointers instead of stopping. The protected track 79 has a sector 0 and ~70 sector IDs, all with
  CRC errors: on Hatari the `.stx` passes, the same `FULL.PRG` on a plain `.st` fails and the pointers are
  cleared. **The reconstruction has no copy protection** (removed 2026-12-06: no new original floppies will be
  made): game_main skips the check and its reaction, so the programs built from the C run from any disk, and
  the tests run the original with the same slice skipped (`recreate/oracle_patches.py`). The check and its
  reconstruction (verified, batch 114) are in the history before that date.
- **`.PAK` files.** File header: packed size, unpacked size (two big-endian longs), then blocks of a
  byte-pair dictionary scheme with byte reuse (`decompress_pak_data`). The unpacked payload is a
  container: `word count; long offset[count];` then the entries, and
  `load_pak_resource(name, entries[])` turns the offsets into pointers. A full-screen entry is a
  DEGAS `.PI1` (resolution word, 16-colour palette, 32000 bytes of pixels, 32-byte colour-cycle
  block), which is why `show_pak_screen` reads the palette at +8 and the pixels at +0x28.
  `tools/pak.py` decodes, splits and previews them (format spelled out in its docstring):
  ```bash
  python3 projects/fmp/tools/pak.py projects/fmp/bin/*.PAK -o /tmp/fmp_pak --png
  ```
  `tools/test_pak.py` pins the format on synthetic files and, where `bin/` is present, on all 13
  game files.
- **Board model.** 84 units of 16 bytes (`unit_table`: owner, type, shots, flags, hex, cargo) on
  a 37x24 hex board kept column-major in byte/word maps (`unit_map`, `hex_flags`, `pontoon_map`); ore is a
  `unit_map` value `>= 0xf0`. The board is drawn turned: a hex column runs across the screen. The tide
  (`NORMALE` / `BASSE` / `HAUTE`) picks one of three terrain maps and is drawn per turn in advance
  (`tide_schedule`); weather layers let a player see it coming (`tide_forecast_screen`).
- **Rules in code.** A shot takes two units in range and 2 action points; unused action points carry
  over in steps of 5 up to 10 (`human_turn`); two tanks on adjacent mountains are neutralised
  (`check_mountain_tanks` → "PENALTY"); a pontoon must touch land or another pontoon or it sinks with its
  load (`drop_unconnected_pontoons`); the super tank (type 2) shoots 3 hexes, a tank 3 from a mountain, else 2
  (`hex_in_fire_range`); the score is units + 2 × ore aboard the astronef (`compute_scores`).
- **Computer players** run a byte-coded command list per player (`ai_commands`, interpreter
  `run_ai_command`) and read their turn-2 deployment from `deploiNN.dep` on the disk, NN = landing site.
  How they decide what to attack, move and gather: `COMPUTER_PLAYER.md`.
- **Sound** is digitised samples played through the YM2149 volume registers from an MFP Timer A
  interrupt (`play_sample`), the effects from `sonful.pak`, the music a sample sequence from `musique.pak`.
- **Save / load** share one routine (`transfer_game_file`, given Fopen/Fread or Fcreate/Fwrite) and one
  ordered walk over the saved variables (`walk_game_state`), so the two cannot drift apart.
- **Target.** The reconstruction must build to a program that runs on a 520 ST/STE (68000, 512 KB).

## Easter eggs and hidden keys

Found while reading the program, not checked against the manual, so a "hidden" key may be documented there.

- **The programmer's photo** (`handle_hotkeys` @ $14CB8, `pause_easter_egg` in `recreate/src/game.c`).
  About one pause in ten (P during a turn: `random16() % 10 == 0`), with the game disk in the drive, shows
  `BEST.PAK` in place of the dimmed board. `BEST.PAK` is a digitised greyscale photograph that nothing else
  loads, captioned "  PROGRAMMING" / "BY ROLAND MORLA". A key release and a new press bring the paused board
  back. To see it, pause and unpause until it shows (`tools/pak.py bin/BEST.PAK -o out --png` renders it).
- **The default player names are the credits** (`computer_names` @ $2963C, `recreate/src/setup.c`). The first six
  names go with the humans' page of the set-up screen, the last six with the computers' (CALVIN ROBOT INC, DELIRIUM
  GALAXY, HEYWOOD CLARKE, DEREC CONSORTIUM, CHEATER HIJACKER, BLACK STAR). Five of the twelve point to people or companies in the credits (`CREDITS.PAK`):
  - IRON GUTS MORLA: Roland Morla, algorithms and programs;
  - WONDER NATHALIE: Nathalie Delance, graphics;
  - REBEL FRANK: Franck Drevon, graphics;
  - CAPTAIN'BROCARD: Bertrand Brocard, director;
  - DELIRIUM GALAXY: Ludodélire, the licensor.

  ASTRO KILLER, COMPUTERMINATOR, CALVIN ROBOT INC, HEYWOOD CLARKE, DEREC CONSORTIUM, CHEATER HIJACKER and
  BLACK STAR have no match in the credits.
- **J: hand your side to the computer** (`ask_robot_takeover` @ $145F4). During a human turn, J shows
  "ROBOT ?". A second J makes the current player a computer player (`player_is_computer` = 1) and ends the
  turn. Any other key cancels. There is no way back: the player stays a computer for the rest of the game,
  and a saved game keeps them that way.
- **Ctrl during deployment: free placement** (`human_deploy` @ $17246, `deploy_drop` in
  `recreate/src/landing.c`). While units are set down from the astronef, Ctrl toggles a mode that drops a
  unit on any free hex of the board, ignoring the landing zone, the terrain (a tank on the sea), and the
  coast rule for boats and pontoons. It only checks that the hex is free (`can_drop_at`). A barge is not even
  checked for that: it goes down wherever its second hex is on the board, over any unit already there. Nothing on screen shows the mode. Most likely a developer's debugging aid
  left in the game.

## Layout

`recreate/` is the C reconstruction, wired to the shared differential harness (`recreate/README.md`,
`recreate/STATUS.md`; `make -C projects/fmp/recreate venv test`).

`manuals/` holds the game's manual in Markdown, in French, English and German; the three match line for line.
They also cover what the release build adds: the hard disk, quitting to the desktop, the STE's keys.
`modules.txt` maps the binary back to its source files (address ranges, one line per module);
`reapply.sh` then also writes `decomp/<module>.c/.h` (generated, not committed, like `decomp.c`).
`bin/` (game files, not distributed, needed by the analysis and the checks but not by the build — where to get the
disk image and how to unpack it: `recreate/README.md`, "Play it"), `names.txt`, `run.sh` (bootstrap,
wipes names), `reapply.sh` (apply `names.txt`, re-export `decomp.c`). The headless scripts find Ghidra and its JDK
through `tools/ghidra_env.sh` (the root `README.md`, "Installing Ghidra").
