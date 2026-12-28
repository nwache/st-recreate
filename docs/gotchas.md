# Gotchas

Each of these has cost time at least once. Full Metal Planète's instances, with batch numbers and the functions
involved, are in [`projects/fmp/recreate/GOTCHAS.md`](../projects/fmp/recreate/GOTCHAS.md).

## Builds and stale results

- **Force the rebuild before trusting a result.** `make` relinks nothing after an edit in the same second as
  the last build, a failed build leaves the previous library on disk for the tests to pass against, and Python
  serves stale `__pycache__` bytecode. All three make a live mutant look survived. `mutate.py` deletes the
  library before each build and runs pytest with `PYTHONDONTWRITEBYTECODE` for this reason; do the same by hand.
- **Never edit `src/` or `test/` while a mutation test runs.** `mutate.py` writes each mutant into its own slot,
  `build/mutate/<slot>/`, and never over the project's file, but every mutant's build compiles the rest of `src/`
  and its suite imports `test/` as they are at that moment: an edit mid-run judges later mutants by other code.
- **A mutation timeout must follow the cases' cost.** A run past the timeout counts as killed (an endless loop in
  the C), so a fixed timeout shorter than the cases would "kill" every mutant by the clock. The timeouts come from
  the unmutated run, timed first (4x, never under 20 s), and that run must pass.
- **A frame loop's mutant survives when it changes only a drawing the next pass paints over.** The differential
  compares the state a case ends in. A loop that draws the back screen and swaps every pass keeps only the last
  pass's drawing, plus the front screen's one before it. A drawing made only on earlier passes is never compared.
  To pin one, end a case on a pass that draws it. Otherwise list the mutant as unpinned with that reason.
- **An oracle refusal names every cause, so testing it for one phrase can let another through.** A generator that
  keeps a script whose only fault is "a store that never came due" must also refuse when the message says "has no
  model" (an unmodeled OS call in the same run).
- **A case that loads the game's files needs its screens clear of the heap and the staged files.** A decompressor
  that keeps its tables in a buffer a case placed over the heap or the staged-file window decompresses forever once
  a load overwrites them. Keep case-placed screens and banks in a gap neither uses.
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
  Musashi do not fault, so only the Hatari smoke run shows it. Assemble such a value byte by byte.
  The compiler can undo that: GCC 16 joins adjacent byte loads or stores into one word or long access even at an odd
  address, with `-mcpu=68000` (which already implies `-mstrict-align`). Pass `-fno-store-merging
  -fdisable-tree-bswap` to the target build (the first stops the stores, the second the loads;
  `-fno-expensive-optimizations` also stops the loads but can miscompile elsewhere) and scan the linked program; a
  `volatile uint8_t *` keeps the bytes apart whatever the flags. A by-value copy of a struct of bytes, or
  `__builtin_memcpy`, still moves words and longs: keep those to even data.
- **An address is a 32-bit number.** `image + BASE + (uint32_t)((int32_t)i * 2)` with `i = -1` adds 4 GB on a
  64-bit host. Sum first: `image + (BASE + ...)` (the catalog suite's lint refuses the split form).
- An array the original keeps in its frame and passes down by address is a `FRAME_ARRAY` on the image model: a slice
  of the image's stack band on the host, so the callees' view is compared. Native C on the target makes it a plain
  local array.
- Deep call chains can write past the kit's default 0x400 bytes of stack scratch: set `stack_scratch` in
  project.toml, and say in the comment which chain needs it.
- The splice grows the program. When the spliced program, loaded higher by the splice test, reaches the Malloc
  arena, move `heap_base`; generators that keep scratch above the program constrain the splice the same way
  (build it at `-Os`, and have its test refuse a program that reaches them).
- **A register the caller left.** The original compiler may keep d3-d7 across calls, so a callee that reads one before
  writing it sees its caller's value -- under the harness 0, in the game whatever the caller held. Splicing every
  function makes that the C's job: find every such read with a byte-level taint over the original, and carry the
  values in shadows the stubs load from the CPU.
- **Code that is not a function.** A proof that walks from function entries misses code the listing keeps as data
  and the C hands out as an address: a bare `rte` installed as an interrupt vector, a routine reached only through
  Supexec. Filling everything that is not kept with ILLEGAL and checking every address the C holds against what is
  kept finds such code; the walk does not.
- **Native code and absolute low memory.** The TOS system variables (V_BAS_AD, FRCLOCK) sit at fixed addresses
  wherever the program loads, so native C reads them from address 0. GCC refuses a dereference through a constant
  null base once it inlines one (`-Warray-bounds`: an error in the target build, a warning on the host), so hide the
  zero behind an empty asm.
- **What the target comparison sees.** Retiring a host differential can silently drop checks the host made (the chip
  ledgers, say, while memory and the TOS ledgers are still compared). When a mutant survives that an older batch
  pinned, ask what the current harness still compares.
- **A const table the generators poke.** A table the program never writes is `const` in native C, and GCC folds a
  constant index into it from the initializer, so a generator poking that table no longer changes what the C reads.
  Generators keep such tables as the original has them, and vary only what the game varies.
- **volatile does not make one instruction.** Where the original adds to memory in one instruction (`add.w d1,mouse_x`)
  that an interrupt cannot split, a volatile `x = x + d` in C is a load and a store, and an interrupt between them
  that writes the same word is lost. Keep the single instruction (inline `add.w`) where a higher-priority interrupt
  shares the word, and order plain stores before the volatile flag that publishes them with a compiler barrier.
- **A new pinned range and the standalone data.** A standalone build that links the original's data blocks around
  the C's pinned definitions fails to link ("cannot move location counter backwards") when a batch pins data a
  block still holds: regenerate the blocks after a batch pins new TEXT or DATA.
- **An address the OS model keeps.** Most strings can become C literals, but one whose address the OS records is part
  of the compared state: the kit's Fsfirst, like TOS's, keeps the search pattern's address in the DTA, so that
  pattern stays pinned at its original address; a literal elsewhere differs there.

## Generators

- The harness stages files at `$C0000` (the staged-file window): a case must not put data there. It is harmless
  until a case also stages a file the run WRITES, and then only the candidate may crash (a wild pointer the
  oracle's 24-bit bus masks).
- **A hand-run `emu.run` in a debug script must pass the project's `entry_regs`** (a4 for a small-model program).
  Without them every a4-relative global reads the vector page, and a wait that the suite runs fine looks like a
  stalled schedule.
- **A disk swap** (the game asking for another disk) is a scheduled store to a staged file's absent flag:
  `harness.stage_files(files, absent=[name])`, `harness.fs_absent_flag(handle)` (TRAP_MODEL.md, "A name DECLARED
  ABSENT"). Fopen of the name answers EFILNF until the store clears the flag.
- A random world state can be one the game never reaches; derive it through the game's rules (`generators.md`).
- A generator that pokes a field and then recomputes derived state loses the poke: poke after the recompute.
- **XBIOS Random returns one value per run** (the kit's model). A routine that draws until Random gives a valid pick
  loops for ever unless the case makes the one pick valid.
- **A scratch C run in a generator must be armed as the differential arms it**: `harness.arm_candidate(hw_seed=...,
  scheduled=..., sites=...)`. `_scratch`-style images leave the seeds out, the hardware reads are refused, and the
  run takes a path the real case does not; check `g_os_refusal_count()` after it.
- **A refused action inside a planning loop hangs the whole run.** A loop replans the same action for ever while a
  sound is still playing. A settle loop that adds one clear per spinning wait never gets its settling run back; give
  every sound wait a repeating store instead (`"every": True, "store": True`).
- **A pointer the game sets outside the routine** (at start-up) is the case's to set. Left at a scene's stale value it
  can make the original write over the trap vectors; the symptom is a garbage PC in the next trap, far from the
  cause. Read the stack at the cap (`m68k_get_reg` is exported by liboracle) to find it.
- Sound: a case that starts two samples hangs the original unless the first one's end is scheduled.
- **A generator that validates its scripts with the C lets a mutant shape its own cases.** Under `mutate.py` the scratch
  run is the mutant's: it rejects or prunes exactly the scripts on which it differs from the original, and the
  mutant survives. Validate with the original (an oracle call per script; for a settling run, the per-site arrivals
  read back from `emu._LIB.osh_sched_site_arrivals` when the only refusal is a store that never came due). An oracle
  run meets what a C run capped: a scene whose wait the schedule does not serve spins to the instruction cap, so a
  settling helper returns None for it and the caller draws another; and the settling run needs the case's own cap.
- **Settling with the oracle needs every wait site the C may poll declared.** The oracle never refuses an undeclared
  site, so the case is kept, and the C then fails it with "a poll at a site this case did not declare".
- **A C wait that reads the input bytes directly hangs a generator's scratch run for ever.** A scripted case whose
  script runs out leaves the C spinning: host code has no instruction cap, only the kit's poll cap, and that never
  trips on a plain read. Every wait a scripted case can reach polls through the scheduled-write model and stops when
  the cap is spent. The symptom is a generator that stops yielding; `gdb -p` on the Python process shows the C frame.
- **A low mutation score: measure coverage before writing more cases.** `emu.cov_enable()` / `emu.cov_reset()` before
  the cases and `emu.cov_visited(pc)` after them mark the original's unreached instructions in `listing.asm`. That
  shows which branches no case enters.
- **A question to the original about a splice case must be asked at the case's shift** (`shift=`, generators.md). A
  case drawn at a shifted base and asked at the Ghidra addresses is answered about another scene.
- **The case cache is keyed per generator** (kit cases.generation_fingerprint): its module, the project modules it
  imports, the kit modules that build cases, the program and data, names.txt, the oracle. An edit to a shared world
  model or the kit's cases.py still redraws nearly everything; an edit to one batch's generator redraws only the
  functions that import it. A long draw shows in `make progress` as `drawing k/n`.
- **A pinned native table is checked against the original's bytes at build time**: copy its initializer from the
  program, not from memory or a decompile's reading. A wrong word makes the splice refuse to build, naming the byte,
  before any case runs.
- **A pinned table's extent is a claim about its neighbours.** Words after a table that no code names yet may be the
  next table, read by code still on the image model; the link then refuses the overlap. Size a table by its own
  index range, and list its overrun in a comment instead of pinning it.
- **A mutant that survives on a rare branch: probe the branch first.** Plant a mutant that drops the branch outright;
  if it passes too, no case reaches it, and seeding more of the same world rarely helps when a cheaper plan always
  wins: craft the one scene where the branch is the only outcome.
- **A scene can poke the same address twice under different keys.** A long poked over an earlier layer's word wins
  in the image; a generator that reads the stale word's key places its objects wrongly.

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
  it is unreached code or inline data (a dead call, then strings), which stays as it is.
  `comm` the listing's `; <name> @` lines against the catalog to find both. A body that stops short with no
  computed jump in sight had data typed inside an instruction: a `code` line at the stop point resumes it
  (`ghidra-pipeline.md`, same section).
- **Verify before naming.** Names written from position or a hunch are often wrong until the body is read; mark a
  context-only name `# ctx`.

## Reviews

- One reviewer agent per batch, reading the C against the asm, finds what the cases cannot: argument orders,
  a signed compare where the asm branches unsigned, a byte operation written as a word one.
- A mutant that survives is not always a hole: `replan = 2` where the value is only tested for truth is
  equivalent. Say so in STATUS.md, with the reason, rather than leaving it unexplained.

## A bug of the original the layout reveals

- **The original's own bugs can surface only in the rebuilt program.** An original that reads memory it never wrote
  (an uninitialised Malloc'd block, a stale buffer) depends on what earlier code left there, and a rebuilt program
  lays memory out differently. Reproduce it on the ORIGINAL by poking the leftover bytes in Hatari before calling it
  the C's fault; fix it in the release build only (behind the project's pinned-build define), so the pinned builds
  stay the original for the differential.

## Interactive Hatari on a Wayland desktop

- **Letter keys may never reach the emulated ST.** On a KDE Wayland session with IBus running, a Hatari built on SDL2
  through SDL3's sdl2-compat took its keys through the input method: Return, the F-keys and the keypad arrived, plain
  letters did not, with the symbolic and the scancode keymap alike. It looks like a program bug until the live session
  is read through `--cmd-fifo`: no scancode ever reaches the ACIA handler. Start Hatari under XWayland with the input
  method off for it alone: `SDL_VIDEODRIVER=x11 XMODIFIERS=@im=none hatari ...`. Headless runs (`hatari-event`, the
  SDL dummy driver) are not affected, which is why every scripted check passes.
- **Frame skipping hides short effects.** `nFrameSkips = 5` draws one frame in six: a 0.3 s palette flash goes unseen.

## Scripted Hatari checks

- **`_v_bas_ad` ($44E) is not the screen on display.** A game that swaps screens by hand writes its BACK screen there
  (the logical screen TOS draws on); the Shifter shows the other. Reading 32000 bytes at `_v_bas_ad` compares a
  screen nobody saw. Read the program's own front-screen pointer, or the Shifter's video base.
- **A relocatable link does not keep neighbours adjacent.** Two globals the original keeps side by side can land
  anywhere in a release build: poke each by its own symbol, never one long over both.
- **A re-pressed key lands in the next screen.** Repeating a key until a marker fires is safe only while the key
  means nothing past it: a Return re-pressed past a prompt picks the next screen's button. Press once, then wait for
  the marker.
- **A key held across a Pexec belongs to the child.** The key-up goes to whichever IKBD driver is installed when it
  arrives: if the child installed its own, the parent's last-key state keeps the key after the child exits. Hatari
  holds a scripted key longer than a GEMDOS drive takes to start a child, so the parent sees a key nobody is pressing.

- **`--auto` does not reach a disk image.** Hatari's `--auto` works through its folder drive; on an ACSI image, EmuTOS
  starts a program named by a `#Z 01 C:\PATH\PROG.PRG@` line in the image's `EMUDESK.INF`.
- **A program read off a real file system is in RAM twice**, once in a disk buffer, so a search for its TEXT finds two
  copies. A test program with one GEMDOS fixup tells them apart: only the loaded copy has it relocated.

## A game that goes back to the desktop

- **A key held across the program's start repeats for ever after its exit.** The key that opened the program is let go
  under the game's own keyboard driver; TOS never sees the release and repeats the key once its driver is back. Before
  taking the keyboard, wait until no key repeats (Cconis empty for longer than Kbrate's delay).
- **The current folder may be the parent's too.** Under Hatari's folder drive a child's Dsetpath outlives it: put back
  the folder Dgetpath gave at the start.
- **A disk error raises the desktop's alert over the game** unless etv_critic is replaced: Setexc 0x101 with a handler
  that returns the error it was given in d0; put the old one back before Pterm.
- **GCC may index two objects from one base outside the program** (a hardware register block and a buffer walked in one
  loop), and no GEMDOS fixup may hold such an address. Hide one pointer from the optimiser (`__asm__("" : "+a"(p))`).

## Host tests of a release fix

- **A fix with no Hatari path can still be shown to bite.** Cut the fixed function out of its source by its
  signature, link it with a harness that stubs everything it calls and hands it the input the original goes wrong on,
  and build it twice: as the release, and with the define that keeps the original's code.
  Assert the release right AND the original wrong: the second assertion is what proves the test sees the bug at all.
- **Test data with a period can hide a wrong offset.** A buffer of `n * 7 + 3` bytes repeats every 256, so a wrong
  offset that is a multiple of 256 reads back equal and the "original wrong" assertion fails. Use bytes with no
  period (a multiplicative hash).
- **AddressSanitizer needs its library installed** (`libasan`); without it `-fstack-protector-all` still catches a
  frame overrun when the overrun reaches the canary -- assert only a nonzero exit, the abort's message varies.

## Speed

- **Green is not fast.** The differential checks what a function does, never its cycles, so a correct C can still be
  too slow on the ST: music losing timer ticks, a scroll crawling, with every case green. An interrupt handler has a
  hard budget: its rate's period in cycles (8 MHz / the timer's rate), less the 44 cycles the exception itself takes.
- **Measure on Musashi.** `emu.run` reports the cycles of each run (`regs["cycles"]`). A splice test that runs every
  case on the original and then on the spliced C gives, wrapped from a pytest plugin, the cycles of both per function
  for the whole catalog in one run (FMP's `make profile` is an example). A case that waits on scheduled input, takes
  an interrupt or stops part-way is not like for like (the C polls memory where the original arrives at its wait
  sites): mark those functions.
- **GCC 16.2 can emit `move.l (a0)+,(0,a0,d0.l)`, which the 68000 runs wrong.** The 68000 steps a source's `(An)+`
  (or `-(An)`) before it computes the destination's address, so when the destination's address uses the same An the
  store lands 4 bytes (a long's size) past what the C asked. GCC can fold a two-pointer copy loop's pointers into one
  (the second as an offset in d0) and keep the old An in its offset; the symptom is whole bands wrong while each piece
  checked alone is right, and a minimal copy of the loop does not reproduce it. Scan every compiled C object for the
  pattern and fail the build (FMP's `release.py`, `refuse_increment_hazards`); write a loop of this shape as inline
  asm with its portable C under `#else`. Code the differential runs is covered; release-only C is not.
- **Hatari's own profiler finds a release build's costs; ticks read by the program do not.** 200 Hz ticks taken inside
  a routine (Supexec around each part) can sum to more than the whole they were part of. `profile on` from a
  breakpoint's `:file` action (symbols loaded first, `symbols autoload off`), opened and closed at two empty
  `noinline` marker functions around the timed loop, then `profile cycles 400` summed per function by address
  (docs/on-target-execution.md has the profiler's other traps). `profile save` wrote names with no data in 2.6.1.
- **Sharing a small helper can cost its inlining.** Making a static helper external so a second file can use it can
  turn each use in a hot loop into a call. Share such a helper as `static inline` in the header, and time the hot
  path after the move.
- **A big movem leaves a loop no registers.** A copy that moves ten longs a `movem` leaves few address registers for
  the loop around it; inlined beside other work, GCC may keep the loop counters on the stack. A `noinline` function
  of its own gives the copy the registers back. Time the hot path when a refactor changes what sits beside such a loop.
- **A linked C program's calls between files are all `jsr` long.** The GNU linker does not shorten them. Joined into one
  assembly file, with the names no other object needs left out of `.globl` (gas never shortens a call to a global symbol),
  `jbsr` becomes `bsr.w` within 32 KB: 2 bytes, 2 cycles and a fixup less each, the compiler's code unchanged (FMP's
  `atari/release/merge.py`).
- **An STE's video registers go first in the VBL routine.** Writes to the video base and counter, HSCROLL and the
  line width that come late in the routine land lines into the frame (the top of each frame from the old picture),
  and a counter written a byte at a time while the video fetches gives whole frames of garbage. Write the registers
  first; log the counter against the base at the write (`$FF8205/07/09` against `$FF8201/03/0D`) to see how late a
  routine is.
- **Hatari's profile is reset by any debugger command.** Between `profile on` and its read, a `savebin`, a `loadbin`
  (a poke) or a breakpoint's arming each enter the debugger and start the profile afresh (an empty `profile symbols`),
  and so does another breakpoint's hit. Set everything up first, then `profile on`, then read it from a breakpoint's
  `:file` action, with no other breakpoint due before it.
- **A benchmark's scene can depend on the build's speed.** A scene that moves at each build's own pace measures two
  builds on different scenes with the same drawing code. Bring the scene to a fixed state before timing it.
- **A VBL routine's cycles decide what the beam shows.** A VBL routine longer than the top border (a pointer
  background copied a byte at a time, say) lets the beam show the background put back before the pointer is drawn
  again, and the pointer blinks. Profile the VBL routine itself (calls and cycles per call), not just the frame.
- **The 200 Hz clock loses ticks under a sampled sound.** Pacing on Timer C (as TOS's `_hz_200`, the same interrupt)
  runs slow while a sample plays. Pace on `_frclock` (the VBL count; Supexec from user mode) when it must keep time.
- **A program's user-mode read of low memory is a bus error.** A trace build reading `_frclock` ($466) from user mode
  stops the program with nothing in the log but a still screen. Read system variables through Supexec (or in an
  interrupt).
