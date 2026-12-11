# Writing a batch's case generator

A function is only as verified as its cases are thorough: the differential compares what the cases make the
code do, and nothing else. A generator's job is to reach every branch of the function, from states the game
itself could be in. Examples are FMP's `projects/fmp/recreate/test/gen_batch*.py`.

## The shape

```python
from recreate_kit.batch.cases import case

@case("my_function", count=40, poison=True, max_insns=200_000)
def my_function(rng, shift):
    while True:
        pokes = world.world(rng, shift)          # a random but consistent game state
        ...                                      # bend it toward the branch this case is for
        yield [arg1, arg2], pokes                # args in the catalog's order; pokes {address: bytes}
```

- `rng` is seeded from the function's name: a case is reproducible, and the list of cases changes when the
  generator's random draws change (an added `rng.random()` shifts every later case).
- `shift` is the load-base difference the splice test uses (it loads the program `0x4000` higher). Addresses
  inside the program get `+ shift`; scratch addresses outside it do not -- and that includes a schedule's wait PCs
  and sites, which are the original's instructions (FMP's `wait_for_press` cases stalled until they moved). A
  generator that cannot honour a shift (one that settles its cases by running the original on a scratch image at
  the Ghidra addresses, `test/oracle_call.py`) yields nothing when `shift` is set: the splice test then runs its cases at
  the Ghidra base.
- `count` cases per run; keep each case fast enough that the whole suite stays a few minutes under xdist.
- `max_insns`: the oracle's instruction cap; raise it for a function that walks the whole board or animates.
- `shards` (default 1): split a slow function's cases over at least that many pytest items, so xdist's workers run
  them side by side. The host suite splits round-robin (item k runs cases k, k + shards, ...); a target suite with
  measured costs (FMP's `make test`, the kit's `progress.plan_items`) makes as many items as keep each near 90 s,
  packing the cases by their cost, and `shards` is only its floor. Without the case cache (below) every item draws
  the whole stream; with it, the stream is drawn once and the other items read it. `RECREATE_CASE_SHARDS=n`
  overrides every generator's with n round-robin items (mutate.py sets 1).
- The case cache (`project.toml` `[batch] case_cache = true`; kit `cases.drawn`): each function's drawn cases are kept
  in `build/cases/`, one file per (function, seed, shift), under a fingerprint of what that function's generation
  reads: its generator's module and the project modules it imports, project.toml, names.txt, the program and its
  data, the kit's case-building Python and the oracle library; a change to any of them draws that function afresh. The first
  shard to want a stream draws it under a lock and the others read it, so a sharded generator's settling costs once,
  and a repeat run none. Opt in only when no generator calls the C: the candidate library is not in the fingerprint.

## Build cases from the game's data, not fabricated records

- Start from a state the game produces (FMP's `world.py`), then change only what the branch needs. A field
  set to a value the game never writes can make the C and the original agree on a path the game never takes.
- If the game's data cannot reach a branch at all, do not force it: record it in STATUS.md as unpinned, with
  the reason.
- Random states can block everything (FMP: random hex flags boxed every unit in, so no move was ever legal).
  Derive the state through the game's own rules (FMP's `gen_batch12._terrain`, `_retide`).

## Ask the original, never the C

A generator that needs an answer to build its case (the hex under a click, a route's costs, whether a site is taken,
which wait sites a script reaches) runs the ORIGINAL routine on the oracle, never the reconstruction: under
`mutate.py` the C is the mutant, and a case shaped by it lets the mutant pick its own cases. FMP's
`test/oracle_call.py` does it with the catalog row's calling convention:

- `run(name, args, image=None, pokes=None, max_insns, shift=0, **emu.run options)` -> (final image, registers);
- `result(...)` -> d0 masked to the row's result width; `into(memory, name, args)` runs on a bytearray in place;
- `arrivals(name, args, pokes, schedule, sites, max_insns)` -> {site: arrivals}, or None when the run is refused for
  anything but an unused schedule entry (`only_unused_stores`): a settling run;
- an entry with outputs by pointer goes through the original's own store-to-memory entry (`hex_at_screen` calls
  `screen_to_hex`, its two words read back from `OUT_WORDS`).

**Pass the case's shift.** A splice case moves every program address by its shift and leaves its scratch buffers
where they are; `shift=shift` loads the original at the same shifted base (`oracle_call.case_image`), so it reads the
case's globals, and the program pointers inside them, where the case put them. Without it the question is answered
about another scene: at shift 0x4000 FMP's handle_hotkeys forecast the pause key's easter egg from a random state
0x4000 below the case's and spun on a release it never scheduled, and human_deploy's pins never finished, so their
draw never ended. Two cases need no shift: a call that reads only the program's fixed tables (hex_direction_to on a
plain image), and batch 92's `_scratch`, which moves a splice case's addresses back to the Ghidra ones itself (its
callers read the answers there). A settling generator whose whole scene runs the original still draws at shift 0 only
(`while not shift`): its cases' settled schedules are the Ghidra addresses'.

## Make coverage deterministic

- **Check that the main path is reached.** Count the cases with a nonzero result, or use per-case coverage:
  the oracle records which addresses ran.

  ```python
  import harness, emu                            # harness first: it binds the kit
  from recreate_kit.batch import suite
  emu.cov_enable(True)
  for n, (args, pokes) in enumerate(generator.make(rng, 0)):
      emu.cov_reset()
      suite.run_case(function, args, pokes, False, "probe", generator.max_insns)
      print(n, emu.cov_visited(0x245e4))         # did this case reach the branch at $245E4?
  ```

- **Cycle scenarios** rather than hoping a random draw hits a rare branch: a `SCENARIOS` tuple indexed by the
  case number (FMP batch 96: plain, load, refused, each way a haul breaks, no haul) puts every branch in a known
  case.
- **When a scenario stops reaching its branch, trace it.** FMP batch 96's "refused" cases never reached the
  refusal: the ore they placed beside a barge landed on sea, which the game's ore-blocking bits (a tank's barred
  bits, unit_terrain_masks[TANK]) mark untakeable, so the entry was dropped before the load. Print the state the
  function sees at the branch's inputs.

## The poison pass

`poison=True` lets the harness run each case a second time with untouched memory flipped, to show which bytes
the function really read. Turn it off when:

- the function overwrites bytes it first reads (a list terminator, a header it rewrites): the flip inverts it;
- a flipped byte makes the original hang (FMP: a flipped SAMPLE_PLAYING byte makes every sound wait forever).

## Waits on interrupts, and hardware reads

There is no interrupt on the host. A busy-wait on a byte an interrupt writes is driven by the kit's
scheduled-write model (`include/sched.h`): the case puts the stores and the wait sites in `pokes` under
`cases.SCHEDULE` and `cases.WAIT_SITES`, and both sides see the byte change at the same point. A read of a
modeled hardware register takes its value from `cases.HW_SEED`; a VOLATILE one read several times a run takes a
list, one byte per read (`{0xff860d: [b0, b1, ...]}`: TRAP_MODEL.md, "Hardware sequences and the DMA/FDC group").
A read of a YM2149 register through the direct ports ($ff8800) takes its value from `cases.PSG_SEED`
(`{register: byte}`).

A wait that should end at every poll (a sample that has always played out by then) takes one repeating entry:
`{"pc": site, "nth": 1, "addr": FLAG, "width": 2, "value": 0, "every": True, "store": True}` stores the value at
every arrival (without `store`, `every` ADDS it: the swap tick). FMP batch 97 uses it for a whole computer turn.

A binding to a call the kit has no model for (a library wrapper: push the arguments, trap, return d0) takes a
DECLARED call in its case's pokes: `{cases.DECLARED_CALL: {"trap": 14, "function": 8, "words": 9, "result": 0}}`. Both
sides log the call and its argument words and return the declared result (TRAP_MODEL.md, "Declared calls"); the
call's effects are not modeled, so this verifies argument order and d0 only.

A routine that never returns, and reaches its catalog `stop` (a halt) only after hours of play, takes a nearer end
per case: `{cases.STOP: callee_entry}`. The original's run ends at that PC's first arrival, and its C ends there
with `if (sched_stop_at(CALLEE_PC)) return;` just before the call. A case whose original never gets there, or whose
C never stops there, is refused; D0 is not checked (kit README, "A case's own stop").

Predicting how many waits a run makes can be impossible by hand (an animated move plays one sound per step).
FMP's `gen_batch92._settle` runs the C on a scratch copy of the case first, counts the waits, and schedules
exactly those stores. A second sound started in the same run waits for the first: without its clear scheduled,
the original hangs.

## When a case fails

- The harness's report names the first differing bytes and their addresses; `names.txt` tells you which
  global that is.
- Every suite draws a function's cases from the same seed (`cases.case_seed`: crc32 of its name), so a failing
  case is case n of that stream everywhere: on the target at the splice's shift (or at shift 0 for a generator that
  settles there), on the host (`make host`) at shift 0. A case that fails only at the shift is often a generator
  asking the original about it at the Ghidra addresses (`oracle_call` without `shift=`, above).
- A refusal (`hw_stale`, stack guard, poked-input block) is the harness saying the case left what it models;
  the message names the cause. FMP batch 96's deep frames needed `stack_scratch = 0x800` in project.toml.
