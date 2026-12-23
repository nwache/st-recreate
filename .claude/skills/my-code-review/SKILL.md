---
name: my-code-review
description: Pre-commit code-review gate for st-recreate (and any repo with the same bar). Reviews the current diff — or a given rev range / paths — with independent reviewer agents at a chosen effort level (low|medium|high|xhigh|max, default high), verifies every finding against the code, and reports the survivors ranked by severity. Use before committing reconstructed code, harness changes, tooling (Ghidra scripts, shell, Python) or names.txt sweeps; CLAUDE.md names it as the gate to run at `high`. Invocable by an agent itself, unlike the built-in /code-review.
---

# my-code-review — the pre-commit review gate

The bar: **code an agent or human can read and safely extend months from now.** The author session
does not judge its own diff; independent reviewer agents do, and the orchestrator verifies what they
report before anyone acts on it.

## Arguments

`[level] [target] [--fix]`

- **level** — `low` | `medium` | `high` (default) | `xhigh` | `max`. Drop below `high` only for a
  genuinely small change. `max` only when the user or CLAUDE.md asks for it.
- **target** — default: everything uncommitted (`git diff HEAD` plus untracked files under the paths
  the change touches — read `git status --short`'s `??` lines; a new test file left untracked is a
  finding). Otherwise a rev range (`main..HEAD`, `HEAD~3..`) or paths.
- **--fix** — after the report, apply the confirmed in-scope findings, rebuild, re-run the tests,
  and re-report with each finding's outcome. Without it, never edit.

## Procedure

### 1. Scope the diff

1. Collect the diff and the list of touched files. Note the kind of each: reconstructed C
   (`recreate/src`, `include`), differential tests (`recreate/test/test_*.py`), target-only code
   (`atari/`), Ghidra scripts (`tools/ghidra_scripts/*.java`), shell / Python tooling, name maps
   (`names.txt`, `modules.txt`), docs.
2. Read the project's own rules that apply: the repo's `CLAUDE.md` (working conventions, pre-commit
   gates), and for reconstruction the project's `recreate/README.md` and `STATUS.md`.
3. If the diff is empty, say so and stop.

### 2. Fan out reviewers

Spawn reviewer agents with the Agent tool (read-only work: `subagent_type: "general-purpose"` with an
explicit "do not edit files, do not commit" instruction). Give each the diff target, the files'
kinds, and ONE lens below; ask for findings as
`file:line | severity (high/medium/low) | one-sentence defect | concrete failure scenario | confidence`.
Reviewers must read the surrounding code and, for reconstruction, the original's disassembly or
decompile — not just the diff hunks.

| Level | Reviewers |
|---|---|
| low | 1 agent, lenses A + C together, high-confidence findings only |
| medium | 2 agents: A, C (+D folded into C) |
| high | 3 agents: A, B, C+D |
| xhigh | 4 agents: A, B, C, D |
| max | 5 agents: A, B, C, D, plus a second A on the largest file |

**Lens A — correctness.** Edge cases and every call site the diff touches. For reconstructed code,
a line-by-line read against the original's asm: signed vs unsigned compares (`blt`/`bcs`), `ext.l`
sign extension, 16-bit wrap where the original keeps a word, `dbf` loop counts (runs n+1 / skips on
0), byte vs word stores, alignment, a guard the original does NOT have written in anyway. For
tooling: error paths, quoting, idempotence (re-running must not duplicate or lose data), globs that
match nothing, a `.gitignore` trailing slash that misses a symlink.

**Lens B — tests and coverage.** A reconstructed function must be green under `make test`
(differential vs the Musashi oracle) and its test must ship in the SAME commit. Look for: branches
the cases never reach (propose a mutation that would survive), fabricated records where real game
data should be seeded, a big fuzz loop that is not sharded across xdist workers, a `poison` pass
that is skipped without a stated reason, D0 / return value not checked where the original returns
one, assertions that infer "the branch fired" from an output the data produces anyway. A diff to
a core's raw pointer arithmetic into the image (bounds, strides) should also pass `make guarded` where it runs
(Darwin/BSD). A change that runs on
target must name its observable surface (memory / trap ledger / hardware-state vector / pixels /
timelines / exit status) — naming none is the finding.

**Lens C — readability and simplicity.** Simplest form that works; logic appearing twice collapses
into a named helper; intention-revealing names; comments say *why*. No raw register names
(`d0`–`d7`, `a1`) or terse locals (`m`, `p`, `rd`) as variable names — semantic names with the
register map in a one-line comment. **No magic numbers:** addresses, struct / field offsets, sizes,
strides, masks get a `#define` / const (even when the meaning is partial: offset + role). Inline is
fine for 0/1, a `<< 3`, a loop's `+ 2`, `& 0xff`. Lines ≤ 160 chars (follow any autoformatter).
Match the surrounding code's comment density and idiom.

**Lens D — docs gate and hygiene.** The surfaces CLAUDE.md requires in the same commit: `names.txt`
for new / renamed functions and globals; `recreate/STATUS.md` rows and its re-summed Suite line;
`docs/<area>.md` when a mechanism, format or gotcha was discovered; the README when the approach or
layout moved. Also: out-of-scope changes swept into the diff (other projects' files), duplicate
`cmt` lines for one address in names.txt (`awk '/^cmt /{print $2}' names.txt | sort | uniq -d`),
stale comments contradicting the new code, secrets or absolute home paths.

### 3. Verify

For every reported finding, re-read the cited code yourself (and the asm where relevant). Keep it
only if the failure scenario is real: `CONFIRMED` (you can point to the inputs / state that break),
or `PLAUSIBLE` (likely, not demonstrated). Drop the rest. Merge duplicates across reviewers. Split
the survivors into **in scope** (caused by this diff) and **out of scope** (pre-existing or
elsewhere — note them, keep them out of the commit).

### 4. Report

If a `ReportFindings` tool is available and the instructions in context ask for it, call it once with
the verified findings, most severe first (empty list if none survived). Otherwise print a ranked list:

```
[high|CONFIRMED] path/file.c:123 — one-sentence defect
    failure: concrete inputs/state -> wrong output/crash
```

then the out-of-scope notes, then a one-line verdict: **ready to commit** / **fix first**.

### 5. With --fix

Apply only confirmed in-scope findings. Force the rebuild before trusting a test run (`make` may not
relink after a same-second edit, a failed build leaves the old artifact, Python serves stale
`__pycache__`): delete the built library / clear `__pycache__`, rebuild, run the suite. Re-report each
finding with its outcome (fixed / skipped + why / no change needed).

## Rules

- Reviewers and this skill never `git commit`, `git add`, push, or edit outside `--fix`. The
  orchestrator commits after this gate and the docs gate pass.
- Never fabricate a finding to look thorough; an empty, verified report is a valid result.
- Keep findings about the diff. A style preference with no failure scenario is not a finding.
