# Full Metal Planète: the gotchas as they were met

The generic rules are in [`docs/gotchas.md`](../../../docs/gotchas.md); this file keeps the FMP instances behind
them (batch numbers, functions, addresses), as they were recorded during the reconstruction.


## Builds and stale results

- **Force the rebuild before trusting a result.** `make` relinks nothing after an edit in the same second as
  the last build, a failed build leaves the previous library on disk for the tests to pass against, and Python
  serves stale `__pycache__` bytecode. All three make a live mutant look survived. `mutate.py` deletes the
  library before each build and runs pytest with `PYTHONDONTWRITEBYTECODE` for this reason; do the same by hand.
- **Never edit `src/` or `test/` while a mutation test runs.** `mutate.py` writes each mutant into its own slot,
  `build/mutate/<slot>/`, and never over the project's file, but every mutant's build compiles the rest of `src/`
  and its suite imports `test/` as they are at that moment: an edit mid-run judges later mutants by other code.
- **A mutation timeout that does not follow the cases' cost kills every mutant.** A run past the timeout counts as
  killed (an endless loop in the C), and until 2026-12-03 the timeout was a fixed 20 s: a function whose first 30
  cases take longer had every mutant "killed" by the clock (FMP batch 120's play_turn, 5 min for 48 cases). The
  timeouts now come from the unmutated run, timed first (4x, never under 20 s), and that run must pass.
- **A frame loop's mutant survives when it changes only a drawing the next pass paints over.** The differential
  compares the state a case ends in. A loop that draws the back screen and swaps every pass keeps only the last
  pass's drawing, plus the front screen's one before it. A drawing made only on earlier passes (FMP's fire marks, a
  panel's position or the cursor while an item is carried) is never compared. To pin one, end a case on a pass that
  draws it. Otherwise list the mutant as unpinned with that reason (FMP STATUS, "Mutation rerun, 2026-12-04").
- **An oracle refusal names every cause, so testing it for one phrase can let another through.** A generator that
  keeps a script whose only fault is "a store that never came due" must also refuse when the message says "has no
  model" (an unmodeled OS call in the same run). FMP's gen_batch121 and gen_batch122 do.
- **A case that loads the game's files needs its screens clear of the heap and the staged files.** The board
  scenes' screens and banks sit at 0x80000-0xd8000, inside FMP's heap (from 0x58000) and its staged files (from
  0xc0000). The pak decompressor keeps its tables at the back screen's start, so a load that overwrites them
  decompresses forever. FMP batch 122 moves both screens to the gap above the heap.
- `mutate.py` cannot place a one-line function body (it reads a body from a column-0 definition to a column-0
  `}`); its mutants then land in the next function.
- Waiting on a background job with `pgrep -f "<pattern>"` matches the waiting shell's own command line and
  never ends. Wait on the job's own notification, or use the bracket trick (`pgrep -f "[m]utate.py"`).
- A shell heredoc with an unquoted delimiter expands backticks and `$`: use `<<'EOF'` for C or Markdown. A
  heredoc nested inside another (a Python heredoc writing a shell heredoc) ends at the first `EOF`.

## The C against the original

- A C function that returns through `moveq` in the original must return a 32-bit type when its catalog
  `result` is `'l'`: the splice test compares all of D0.
- `bset`/`bclr` on memory is a byte operation; on a data register it is a long one.
- **Alignment.** On a real 68000 a word or long access at an odd address raises an address error. The host and
  Musashi do not fault, so only the Hatari smoke run shows it: FMP's `run_ai_command` read a path pointer with
  `be32` at an odd offset, and the first computer move crashed. Assemble such a value byte by byte.
  The compiler can undo that: GCC 16 joins adjacent byte loads or stores into one word or long access even at an odd
  address, with `-mcpu=68000` (which already implies `-mstrict-align`; FMP batch 160: three sites in ai_script.c once
  it went native). FMP's target build passes `-fno-store-merging -fdisable-tree-bswap` (splice.py's
  ALIGNMENT_FLAGS: the first stops the stores, the second the loads; `-fno-expensive-optimizations` also stops the loads
  but miscompiled `pack_bytes`, an argument's reload into d1 dropped after a call, caught by `make test`), and test_build_tools.py scans
  the linked program; a `volatile uint8_t *` keeps the bytes apart whatever the flags. A by-value copy of a struct of
  bytes, or `__builtin_memcpy`, still moves words and longs: keep those to even data.
- **An address is a 32-bit number.** `image + BASE + (uint32_t)((int32_t)i * 2)` with `i = -1` adds 4 GB on a
  64-bit host. Sum first: `image + (BASE + ...)` (the catalog suite's lint refuses the split form).
- An array the original keeps in its frame and passes down by address is a `FRAME_ARRAY` on the image model (FMP's
  `include/frame.h` until its native rewrite): a slice of the image's stack band on the host, so the callees' view is
  compared. Native C on the target makes it a plain local array.
- Deep call chains can write past the kit's default 0x400 bytes of stack scratch: set `stack_scratch` in
  project.toml (FMP: 0x800), and say in the comment which chain needs it.
- The splice grows the program. When the spliced program, loaded `0x4000` higher by the splice test, reaches
  the Malloc arena, move `heap_base` (FMP moved it twice, to `0x58000`); FMP's generators also keep scratch from
  `0x50000`, so the splice is built at `-Os` and its test refuses a program that reaches them.
- **A register the caller left.** The original compiler keeps d3-d7 across calls, so a callee that reads one before
  writing it sees its caller's value -- under the harness 0, in the game whatever the caller held. Splicing every
  function makes that the C's job: FMP's `atari/splice/inherited.py` finds every such read (a byte-level taint
  over the original), and `include/regs.h` carries the values in shadows the stubs load from the CPU.
- **Code that is not a function.** A proof that walks from function entries (FMP's `reach.py`) misses code the
  listing keeps as data and the C hands out as an address: FMP's splice still ran the original's bare `rte` at
  `timer_a_idle_irq` (a `var`, installed as the Timer A vector) and, until the copy protection was removed, the
  `bra.w` at `copy_protection_check_sv` (Supexec'd). Filling everything that is not kept with ILLEGAL (FMP's `atari/standalone/`) and checking every
  address the C holds against what is kept finds such code; the walk does not.
- **Native code and absolute low memory.** The TOS system variables (V_BAS_AD, FRCLOCK) sit at fixed addresses
  wherever the program loads, so native C reads them from address 0. GCC refuses a dereference through a constant
  null base once it inlines one (`-Warray-bounds`: an error in the target build, a warning on the host), so hide the
  zero behind an empty asm (FMP's `zero_base()`, include/world_state.h).
- **What the target comparison sees.** Retiring a host differential can silently drop checks the host made: FMP's
  test_splice compared memory and the TOS ledgers but not the chips until batch 131, when a surviving mutant in the
  Shifter write showed it. It now compares the PSG, hardware-read and hardware-write ledgers as well. When a mutant
  survives that an older batch pinned, ask what the current harness still compares.
- **A const table the generators poke.** A table the program never writes is `const` in native C, and GCC folds a
  constant index into it from the initializer: FMP's sfx_09 kept its sonful.pak length although gen_batch60 poked
  random lengths there (batch 133). Generators keep such tables as the original has them, and vary only what the
  game varies.
- **volatile does not make one instruction.** Where the original adds to memory in one instruction (`add.w d1,mouse_x`)
  that an interrupt cannot split, a volatile `x = x + d` in C is a load and a store, and an interrupt between them
  that writes the same word is lost (FMP's ikbd_vbl against the ACIA's mouse packets, batch 136). Keep the single
  instruction where a higher-priority interrupt shares the word (FMP: `add_word_uninterrupted`, inline `add.w`), and
  order plain stores before the volatile flag that publishes them with a compiler barrier.
- **A new pinned range and the standalone data.** FMP's standalone build links the generated `data.S` (blocks of the
  original's data, pinned ranges left out) around the C's pinned definitions. Pinning data that `data.S` still holds
  (batch 137's tile masks in TEXT) makes the link fail ("cannot move location counter backwards"): rerun
  `atari/standalone/extract_data.py` after a batch pins new TEXT or DATA, and run `make standalone` with the smoke.
- **An address the OS model keeps.** Most strings can become C literals, but one whose address the OS records is part
  of the compared state: the kit's Fsfirst, like TOS's, keeps the search pattern's address in the DTA, so FMP's
  `"*.FUL"` stays pinned at its original address (batch 143); a literal elsewhere differs there.

## Generators

- The harness stages files at `$C0000` (the staged-file window): a case must not put data there. FMP's
  `gen_batch33._own_banks` does (the shot and loaded-barge banks at $C0000 / $C8000), harmless until a case also
  stages a file the run WRITES: batch 115's save overwrote them, and only the candidate crashed (a wild sprite
  pointer the oracle's 24-bit bus masks). gen_batch115 moves them to $E0000.
- **A hand-run `emu.run` in a debug script must pass the project's `entry_regs`** (FMP: `a4 = 0x30e6e`). Without them
  every a4-relative global reads the vector page, and a wait that the suite runs fine looks like a stalled schedule.
- **A disk swap** (the game asking for another disk) is a scheduled store to a staged file's absent flag:
  `harness.stage_files(files, absent=[name])`, `harness.fs_absent_flag(handle)` (TRAP_MODEL.md, "A name DECLARED
  ABSENT"). Fopen of the name answers EFILNF until the store clears the flag.
- A random world state can be one the game never reaches; derive it through the game's rules (`generators.md`).
- A generator that pokes a field and then recomputes derived state (a tide that rewrites hex flags) loses the
  poke: poke after the recompute.
- **XBIOS Random returns one value per run** (the kit's model). A routine that draws until Random gives a valid pick
  loops for ever unless the case makes the one pick valid (FMP's kind-5 victim is always player (Random & 3) + 1).
- **A scratch C run in a generator must be armed as the differential arms it**: `harness.arm_candidate(hw_seed=...,
  scheduled=..., sites=...)`. `_scratch`-style images leave the seeds out, the hardware reads are refused, and the
  run takes a path the real case does not; check `g_os_refusal_count()` after it.
- **A refused action inside a planning loop hangs the whole run.** FMP's computer_turn replans the same capture for ever
  when its take-over finds a sound still playing. A settle loop that adds one clear per spinning wait never gets its
  settling run back; give every sound wait a repeating store instead (`"every": True, "store": True`, batch 97).
- **A pointer the game sets outside the routine** (at start-up) is the case's to set. FMP's ai_graph_list_ends_2 ($2B14A) left
  at the scene's value made the original write a move graph over the trap vectors; the symptom was a garbage PC in
  the next trap, far from the cause. Read the stack at the cap (`m68k_get_reg` is exported by liboracle) to find it.
- Sound: a case that starts two samples hangs the original unless the first one's end is scheduled.
- **A generator that validates its scripts with the C lets a mutant shape its own cases.** Under `mutate.py` the scratch
  run is the mutant's: it rejects or prunes exactly the scripts on which it differs from the original, and the
  mutant survives (FMP batch 121: the set-up screen's redraw flag started at 1 passed until the scripts were checked
  by the oracle instead). Validate with the original (FMP's `test/oracle_call.arrivals`: the per-site arrivals, read
  back from `emu._LIB.osh_sched_site_arrivals` when the only refusal is a store that never came due). FMP batch 118 (and 119 / 120, which share its `_settle`) moved to the oracle on 2026-12-04, when its
  pinned take-off cases killed nothing: each mutant had dropped them. Since 2026-12-06 no FMP generator calls the C at
  all: `test/oracle_call.py` runs the original (`run`, `result`, `into` for one function, `arrivals` for a settling
  run), and batches 92-97 settle with one oracle run each. An oracle run meets what a C run capped: a scene whose wait
  the schedule does not serve spins to the instruction cap, so a settling helper returns None for it and the caller
  draws another (batch 97's exact-points scenes); and the settling run needs the case's own cap (play_turn's round:
  4e9, not a turn's 2e9).
- **Settling with the oracle needs every wait site the C may poll declared.** A C scratch run refused a poll at an
  undeclared site, so a C-settled generator (FMP had them until 2026-12-06) silently dropped such scripts; the oracle
  never refuses one, so the case is kept, and the C then fails it with "a poll at a site this case did not declare". FMP batch 118 had to declare
  the panel's free-stuck button's key wait (any random click may land on that button).
- **A C wait that reads the input bytes directly hangs a generator's scratch run for ever.** A scripted case whose
  script runs out leaves the C spinning: host code has no instruction cap, only the kit's poll cap, and that never
  trips on a plain read. Every wait a scripted case can reach polls through the scheduled-write model and stops when
  the cap is spent (FMP batch 118: look_at_board's loop and wait_click_or_4s's release, reached from the turn loop,
  now poll through `select_poll` and `input_released_polled`). The symptom is a generator that stops yielding; `gdb -p`
  on the Python process shows the C frame.
- **A low mutation score: measure coverage before writing more cases.** `emu.cov_enable()` / `emu.cov_reset()` before
  the cases and `emu.cov_visited(pc)` after them mark the original's unreached instructions in `listing.asm`. That
  shows which branches no case enters. FMP batch 118 went from 41% to 90% of human_turn_loop's instructions this way.
- **A question to the original about a splice case must be asked at the case's shift** (`oracle_call` `shift=`,
  generators.md). A case drawn at 0x4000 asked at the Ghidra addresses is answered about another scene; it hid for
  months because the splice test drew 40 cases per function, and surfaced once `make test` ran every case on the
  target (FMP 2026-12-07: handle_hotkeys case 103 spun, human_deploy's draw never ended).
- **The case cache is keyed per generator** (kit cases.generation_fingerprint): its module, the project modules it
  imports, the kit modules that build cases, the program and data, names.txt, the oracle. An edit to world.py or the
  kit's cases.py still redraws nearly everything (the settled scenes take tens of minutes); an edit to one batch's
  generator redraws only the functions that import it. A long draw shows in `make progress` as `drawing k/n`.
- **A pinned native table is checked against the original's bytes at build time** (`FMP_AT`, splice.pinned_problems):
  copy its initializer from the program, not from memory or a decompile's reading. FMP batch 128's tide terrain table
  had one word wrong in its low-tide row; the splice refused to build, naming the byte, before any case ran.
- **A pinned table's extent is a claim about its neighbours.** Words after a table that no code names yet may be the
  next table, read by code still on the image model: FMP batch 156 pinned ai_command_sizes over 25 words "up to the
  next named table", and batch 161's move_class_of_type ($29E4A, read at $2110E) sat inside it -- the link refused the
  overlap. Size a table by its own index range, and list its overrun in a comment instead of pinning it.
- **A mutant that survives on a rare branch: probe the branch first.** Plant a mutant that drops the branch outright;
  if it passes too, no case reaches it, and seeding more of the same world rarely helps when a cheaper plan always
  wins (FMP batch 161's tank-pair shot bonus): craft the one scene where the branch is the only outcome.
- **A scene can poke the same address twice under different keys.** FMP's board scenes poke VIEW_ROW as a long (the
  row, then the column) over an earlier layer's VIEW_COL word, and the long wins in the image. A generator that reads
  the stale VIEW_COL key places its units outside the real view (gen_batch118's `_view` reads the long).

## Ghidra and names.txt

- `run.sh` re-imports and wipes the names: only for the first bootstrap. Iterate with `reapply.sh` (~25 s) and
  read its log for `ERROR` and `local:` lines.
- **`dump_locals.sh` replaces everything below its marker** in names.txt (`# ---- Function variables ...`). A `var` or
  `cmt` line appended after the generated block is deleted by the next dump: add them above the marker.
- **A `sig` line overrides a `proto`** for the same function: to change a signature, delete its `sig`/`arg` lines,
  reapply with the `proto`, then run `dump_locals.sh <proj_dir> <name> <program> <names.txt>`.
- **One `cmt` per address**: `ApplyNames` sets the plate comment, so a second `cmt` line for an address silently
  deletes the first. `awk '/^cmt /{print $2}' names.txt | sort | uniq -d` must print nothing.
- Renaming a parameter commits the signature and renumbers the temporaries: apply parameters first, reapply,
  then name locals from the fresh export, then run `dump_locals.sh` and drop the `local` lines.
- Functions sharing one body (two entry points) refuse local names.
- `<decompile failed: ... adjust input varnodes>` on a plain `link a5` function usually means 2-byte stack
  arguments: commit a `proto` read off the asm (`ghidra-pipeline.md`, "Gotchas").
- **An `fn` line that does not show in the listing** failed silently: a function auto-analysis started a few bytes
  earlier covers the address (a string decoded as code). Drop it with `nofn`; for "N bytes, not code" inside a
  function, look for a computed jump to it and use `code` (`ghidra-pipeline.md`, "Code the analysis missed") -- or
  it is unreached code or inline data (file_selector's $1E992: a dead call, then strings), which stays as it is.
  `comm` the listing's `; <name> @` lines against the catalog to find both. A body that stops short with no
  computed jump in sight had data typed inside an instruction (a `move.w #1,-(SP); jsr abs.l` pair at the 0x10000
  base): a `code` line at the stop point resumes it (`ghidra-pipeline.md`, same section).
- **Verify before naming.** Several FMP names written from position or a hunch were wrong until the body was
  read; mark a context-only name `# ctx`.

## Reviews

- One reviewer agent per batch, reading the C against the asm, finds what the cases cannot: argument orders,
  a signed compare where the asm branches unsigned, a byte operation written as a word one.
- A mutant that survives is not always a hole: `replan = 2` where the value is only tested for truth is
  equivalent. Say so in STATUS.md, with the reason, rather than leaving it unexplained.

## A bug of the original the layout reveals

- **The original's own bugs can surface only in the rebuilt program.** An original that reads memory it never wrote
  (an uninitialised Malloc'd block, a stale buffer) depends on what earlier code left there, and a rebuilt program
  lays memory out differently. FMP's emblem dialog froze only in the release build: a cancel copied a never-filled
  buffer's sprite, sized by its leftover bytes (`projects/fmp/recreate/STATUS.md`, "The emblem dialog's freeze").
  Reproduce it on the ORIGINAL by poking the leftover bytes in Hatari before calling it the C's fault; fix it in the
  release build only (`#ifndef FMP_PINNED`), so the pinned builds stay the original for the differential.

## Interactive Hatari on a Wayland desktop

- **Letter keys may never reach the emulated ST.** On a KDE Wayland session with IBus running, a Hatari built on SDL2
  through SDL3's sdl2-compat took its keys through the input method: Return, the F-keys and the keypad arrived, plain
  letters did not, with the symbolic and the scancode keymap alike. It looked like a program bug (FMP's V / C / X keys
  "did nothing") until the live session was read through `--cmd-fifo`: no scancode ever reached the ACIA handler.
  Start Hatari under XWayland with the input method off for it alone:
  `SDL_VIDEODRIVER=x11 XMODIFIERS=@im=none hatari ...`. Headless runs (`hatari-event`, the SDL dummy driver) are not
  affected, which is why every scripted check passed.
- **Frame skipping hides short effects.** `nFrameSkips = 5` draws one frame in six: a 0.3 s palette flash went unseen.

## Scripted Hatari checks

Each found writing FMP's editor check (`projects/fmp/recreate/atari/release/editor_check.py`):
- **`_v_bas_ad` ($44E) is not the screen on display.** A game that swaps screens by hand writes its BACK screen there
  (the logical screen TOS draws on); the Shifter shows the other. Reading 32000 bytes at `_v_bas_ad` compared two
  screens nobody saw. Read the program's own front-screen pointer, or the Shifter's video base.
- **A relocatable link does not keep neighbours adjacent.** Two globals the original keeps side by side (FMP's
  `mouse_x`, `mouse_y`) can land anywhere in a release build: poke each by its own symbol, never one long over both.
- **A re-pressed key lands in the next screen.** smoke.py's `press_until` repeats a key until a marker fires, which
  is safe only while the key means nothing past it. A Return re-pressed past a disk prompt picked a menu button; an
  F4 re-pressed while a program was still loading opened a dialog in it. Press once, then wait for the marker.
- **A key held across a Pexec belongs to the child.** The key-up goes to whichever IKBD driver is installed when it
  arrives: if the child installed its own, the parent's `last_key` keeps the key after the child exits. Hatari holds
  a scripted key longer than a GEMDOS drive takes to start a child, so the parent sees a key nobody is pressing.

## Host tests of a release fix

Each found writing FMP's `projects/fmp/recreate/atari/release/test_fixes_host.py`:
- **A fix with no Hatari path can still be shown to bite.** Cut the fixed function out of its source by its
  signature, link it with a harness that stubs everything it calls and hands it the input the original goes wrong on,
  and build it twice: as the release, and with the define that keeps the original's code (FMP's `-DFMP_PINNED`).
  Assert the release right AND the original wrong: the second assertion is what proves the test sees the bug at all.
- **Test data with a period can hide a wrong offset.** A font of `n * 7 + 3` bytes repeats every 256: the original's
  wrong glyph offsets (2,048, and 3 x 6,401 for three clipped rows) are multiples of 256, so the wrong rows read back
  equal and the "original wrong" assertion failed. Use bytes with no period (a multiplicative hash).
- **AddressSanitizer needs its library installed** (`libasan`); without it `-fstack-protector-all` still catches a
  frame overrun when the overrun reaches the canary -- assert only a nonzero exit, the abort's message varies.

## Speed

- **Green is not fast.** The differential checks what a function does, never its cycles, so a correct C can still be
  too slow on the ST. FMP's intro music lost Timer A ticks, and its title scroll crawled, with every case green
  (`projects/fmp/recreate/STATUS.md`, "Speed on the ST"). An interrupt handler has a hard budget: its rate's period
  in cycles (8 MHz / the timer's rate), less the 44 cycles the exception itself takes.
- **Measure on Musashi.** `emu.run` reports the cycles of each run (`regs["cycles"]`). test_splice runs every case on the
  original and then on the spliced C, so wrapping `emu.run` from a pytest plugin gives the cycles of both, per
  function, for the whole catalog in one `make test`-length run: FMP's `make profile` (`atari/splice/cycle_profile.py`,
  the ranking in `build/profile/report.txt`). A case that waits on scheduled input, takes an interrupt or stops
  part-way is not like for like (the C polls memory where the original arrives at its wait sites): the report marks
  those functions.
- **GCC 16.2 can emit `move.l (a0)+,(0,a0,d0.l)`, which the 68000 runs wrong.** The 68000 steps a source's `(An)+`
  (or `-(An)`) before it computes the destination's address, so when the destination's address uses the same An the
  store lands 4 bytes (a long's size) past what the C asked. GCC folded a two-pointer copy loop's pointers into one (the
  second as an offset in d0) and kept the old An in its offset. FMP's terrain buffer showed it as whole bands of a view
  wrong while each piece checked alone was right; a minimal copy of the loop does not reproduce it (GCC needs the
  surrounding function). FMP's `release.py` now scans every compiled C object for the pattern
  (`refuse_increment_hazards`) and fails the build; a loop of this shape is written as inline asm with its portable C
  under `#else`. The pinned builds are covered by the differential, which runs their code; the release-only C is not.
- **Hatari's own profiler finds a release build's costs; ticks read by the program do not.** 200 Hz ticks taken inside
  a routine (Supexec around each part) summed to more than the whole they were part of. `profile on` from a
  breakpoint's `:file` action (symbols loaded first, `symbols autoload off`), opened and closed at two empty
  `noinline` marker functions around the timed loop, then `profile cycles 400` summed per function by address: that
  showed FMP's terrain buffer spending its time in C copy loops and clipped tiles, not where the ticks said
  (docs/on-target-execution.md has the profiler's other traps). `profile save` wrote names with no data in 2.6.1.
- **Sharing a small helper can cost its inlining.** Making gfx.c's static `tile_group` and `bank_entry` external so a
  second file could use them turned each overlay tile row into a call: FMP's full map redraw got a fifth slower with
  every test green. Share such a helper as `static inline` in the header, and time the hot path after the move.
- **A big movem leaves a loop no registers.** FMP's window copy moves ten longs a `movem`, so only a few address
  registers are left for the loop around it. Inlined into a function that also inlined other work (`cover`), GCC kept
  the row counters on the stack and the terrain buffer's walk lost 1.5 %, with identical inner loops. Given a
  `noinline` function of its own, the copy got the registers back. Time the hot path when a refactor changes what
  sits beside such a loop.
- **An STE's video registers go first in the VBL routine.** FMP's STE glide pointed the video (base and counter,
  HSCROLL, the line width) after taking the pointer off the outgoing picture: the writes came 2 to 10 lines into the
  frame, the top of each moving frame from the old picture, and a counter written a byte at a time while the video
  fetched gave whole frames of garbage. Write the registers first; log the counter against the base at the write
  (`$FF8205/07/09` against `$FF8201/03/0D`) to see how late a routine is.
- **Hatari's profile is reset by any debugger command.** Between `profile on` and its read, a `savebin`, a `loadbin`
  (a poke) or a breakpoint's arming each enter the debugger and start the profile afresh (an empty `profile symbols`),
  and so does another breakpoint's hit. Set everything up first, then `profile on`, then read it from a breakpoint's
  `:file` action, with no other breakpoint due before it.
- **A benchmark's scene can depend on the build's speed.** frame_bench.py measured FMP's idle frame wherever the edge
  scroll had taken the view since the load, at each build's own scroll pace: two builds measured different scenes
  (5 against 7 VBLs) with the same drawing code. The profiler showed twice the units drawn; the bench now brings the
  view to a fixed place first.
- **A VBL routine's cycles decide what the beam shows.** FMP's release build copied the pointer's background a byte at
  a time (16,000 cycles a copy, against the original's four `move.l` a row) and drew it through longs built and split
  per plane (9,000): about 41,000 cycles a moving frame, longer than the top border, so near the top of the screen the
  beam showed the background put back before the pointer was drawn again, and the pointer blinked. Profile the VBL
  routine itself (calls and cycles per call), not just the frame.
- **The 200 Hz clock loses ticks under a sampled sound.** Paced on the game's Timer C count (as TOS's `_hz_200`, the
  same interrupt), FMP's tide dissolve meant to last 1,730 ticks took 519 VBLs in Hatari, the clock a sixth slow while
  the sound played. Pace on `_frclock` (the VBL count; Supexec from user mode) when it must keep time.
- **A program's user-mode read of low memory is a bus error.** A trace build reading `_frclock` ($466) from the turn
  loop stopped the game at its first pass with nothing in the log but a still screen. Read system variables through
  Supexec (or in an interrupt).
