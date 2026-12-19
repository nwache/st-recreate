#!/usr/bin/env python3
"""Mutation-test a reconstructed source file against its catalog cases.

    make mutate ARGS="src/hex.c [include/hex.h ...] [--max 60] [--seed 1] [--functions a,b] [--jobs N]"

Run from a project's recreate/ directory (kit.mk's `mutate` target does).

Each mutant changes ONE thing on a code line (a comparison flipped, && <-> ||, an integer literal
+1, a condition negated), a candidate library is built from scratch with it (the .so deleted first, so a
failed build cannot leave an old one to pass against), and test/test_catalog.py (the project's catalog
suite, batch/suite.py) runs the cases of the functions that file defines -- or, for a project with a target
(below), the mutant is built as its target program and judged by its target suite. A mutant the cases do not kill
is printed: a branch or a value no case reaches. Stale bytecode cannot serve an old test either: pytest
runs with -p no:cacheprovider and PYTHONDONTWRITEBYTECODE. Name the headers too: the named constants live
there, and a mutant in a header is judged by every catalog function. `--functions a,b` mutates only those
functions' bodies (from the line defining `a(` at column 0 to its closing `}` at column 0) and judges them
by their own cases: a batch's functions, without the rest of a big file. Name a file-static helper too
(its body is mutated, a catalog name's cases judge it); a name defined in none of the files is refused.

Mutants of a .c run `--jobs` at once (default: one per core), each in a slot of its own, build/mutate/<slot>/:
the mutated file is written there, never over the project's (kit.mk's variant build: EXCLUDE_SRC drops the
original .c, EXTRA_SRC adds the copy), and the suite loads that slot's .so (project.RECREATE_LIB), serially
(no xdist, one shard per function): the mutants are the parallel axis. A header mutant gets a copy of the
whole include/ ahead on the include path (a header that includes it then finds the mutated one) and is judged
by the whole catalog, so those run one at a time with the suite spread over `--jobs` xdist workers, each
generator's own shards kept: expensive, a full `make test` per mutant.

A project with a [batch.target] table (project.py, TARGET_KEYS) verifies its C as the target program, and its
mutants are judged that way: a slot runs the project's build script with the mutated copy in place of the file (a
header: a copy of include/ searched first) into the slot's directory, and the target suite runs against what it left
there (its dir_variable naming the slot). The host library is not built for a mutant at all.

`--project DIR` binds another project.toml than this directory's (with its catalog.py): a second program verified
from the same recreate/, its C in this src/ (FMP's emblem editor, emblemes/). Its [batch.target] commands run from
here as usual; whatever selects the program for them (FMP: FMP_SPLICE_TARGET) comes from the environment.

Before any mutant, each named file is built the variant way unchanged and must build (a variant build that
cannot succeed would make every mutant a "did not compile" kill), and the unmutated cases are run on the same
two passes as a mutant (the first FIRST_PASS_CASES cases of each function, then all of them): they must pass,
and their times set each pass's timeout. A mutant that runs past it -- an endless loop in the C -- counts as
killed, so the timeout has to follow the cases' cost: a fixed one "killed" every mutant of a function whose
cases take longer than it. The verdict line counts the kills that were not a failed case (timed out, crashed,
broke the suite's collection, did not compile), so a run whose kills are mostly those can be questioned.
"""
import argparse
import os
import random
import re
import shutil
import signal
import subprocess
import sys
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from queue import SimpleQueue
from threading import Event, Lock

KIT_PARENT = Path(__file__).resolve().parents[2]     # tools/, so `recreate_kit` imports
OPERATORS = [(r"<=", "<"), (r">=", ">"), (r"(?<![<>=!-])<(?![<=])", "<="), (r"(?<![<>=-])>(?![>=])", ">="),
             (r"==", "!="), (r"!=", "=="), (r"&&", "||"), (r"\|\|", "&&")]
LITERAL = re.compile(r"(?<![\w.])(\d+)(?![\w.])")
SUITE = "test/test_catalog.py"            # the project's catalog suite module (a target names its own: [batch.target])
FIRST_PASS_CASES = 30                    # most mutants die in a few cases; a survivor is re-run with all
# A pass's timeout: the unmutated run's time times this, never under the floor. The margin covers the
# machine being busy with the other slots' mutants and builds (the baseline runs alone) and a mutant that
# runs legitimately longer (a loop bound +1); a C loop that never ends goes past any of them.
TIMEOUT_FACTOR = 4
TIMEOUT_FLOOR_SECONDS = 20
# These two mirror cases.CASE_CAP_VARIABLE / SHARDS_VARIABLE: cases.py imports the project's catalog, which this
# module must not need at import (the kit's tests drive Slot on a throwaway project). test_parallel_batch pins them.
CASE_CAP_VARIABLE, SHARDS_VARIABLE = "RECREATE_MAX_CASES", "RECREATE_CASE_SHARDS"
LIB_OVERRIDE_VARIABLE = "RECREATE_LIB"   # project.LIB_OVERRIDE_VARIABLE, likewise

# A suite run's outcome. Every one but PASSED is a difference the suite saw, i.e. a kill, except NOT_RUN.
PASSED, FAILED, CRASHED, TIMED_OUT, BROKE, NOT_RUN, NO_BUILD = (
    "passed", "a case failed", "crashed", "timed out", "broke collection", "not run", "did not compile")
RUNNING, RUNNING_LOCK = set(), Lock()    # the suites under way, killed when the run is interrupted
STOPPING = Event()                       # ...and none started after that


def mutants(lines):
    for number, line in enumerate(lines):
        code = line.split("/*")[0].split("//")[0]
        if not code.strip() or code.lstrip().startswith(("#include", "#ifndef", "#endif", "*", "#ifdef", "#else")):
            continue
        for pattern, replacement in OPERATORS:
            for match in re.finditer(pattern, code):
                yield number, line[:match.start()] + replacement + line[match.end():], f"{match.group(0)} -> {replacement}"
        for match in LITERAL.finditer(code):
            value = int(match.group(1))
            yield number, line[:match.start()] + str(value + 1) + line[match.end():], f"{value} -> {value + 1}"
        if re.search(r"\bif \(", code):
            yield number, line.replace("if (", "if (!(", 1).replace(")\n", "))\n", 1) if line.rstrip().endswith(")") \
                else line.replace("if (", "if (!(", 1).replace(") {", ")) {", 1), "condition negated"


def body_lines(lines, names, found=None):
    """The line numbers of the named functions' definitions, closing braces included: from a column-0 line
    naming one of them up to the next column-0 `}` (a prototype, ending in `;`, is not a definition). The
    names seen go into `found`."""
    inside, keep = False, set()
    definition = re.compile(r"[A-Za-z].*\b(%s)\(" % "|".join(map(re.escape, names)))
    for number, line in enumerate(lines):
        match = definition.match(line)
        if not inside and match and not line.rstrip().endswith(";"):
            inside = True
            if found is not None:
                found.add(match.group(1))
        if inside:
            keep.add(number)
            if line.startswith("}"):
                inside = False
    return keep


def catalog_names(functions, chosen):
    """the catalog rows whose C definition --functions names (a row's `symbol` when it has one: fmp_main is main's),
    by the catalog name the suite's test ids use"""
    return [f.name for f in functions if (f.symbol or f.name) in chosen]


def outcome(returncode):
    """a finished pytest run's outcome by its exit status"""
    if returncode == 0:
        return PASSED
    if returncode == 1:
        return FAILED
    if returncode < 0:                   # a signal: the C crashed the suite
        return CRASHED
    if returncode in (2, 3):             # interrupted / internal error: a generator calls the candidate at import
        return BROKE
    return NOT_RUN                       # 4 usage error, 5 nothing collected: the selector or the setup is wrong


def _kill(run):
    try:
        os.killpg(run.pid, signal.SIGKILL)
    except ProcessLookupError:
        pass


class Slot:
    """A concurrent mutant's build directory under `recreate`/build/mutate and the candidate .so built there -- or,
    for a project with a `target` (project.toml [batch.target]), the target program its build script leaves there."""

    def __init__(self, recreate, lib_name, index, target=None):
        self.recreate = recreate
        self.dir = recreate / "build" / "mutate" / f"slot{index}"
        self.lib = self.dir / lib_name
        self.target = target

    def build(self, path=None, text=None):
        """Build the candidate with `path` (a project source) replaced by `text`; nothing replaced when None.
        False when it does not compile."""
        shutil.rmtree(self.dir, ignore_errors=True)
        self.dir.mkdir(parents=True)
        if self.target is not None:
            return self._build_target(path, text)
        variables = []
        if path is not None:
            relative = path.relative_to(self.recreate)
            if path.suffix == ".h":                    # the whole include/ copied: its other headers include it
                include = self.dir / relative.parent
                shutil.copytree(path.parent, include)
                variables.append(f"EXTRA_CFLAGS=-I{include.relative_to(self.recreate)}")
            else:
                variables += [f"EXCLUDE_SRC={relative}", f"EXTRA_SRC={(self.dir / relative).relative_to(self.recreate)}"]
            copy = self.dir / relative
            copy.parent.mkdir(parents=True, exist_ok=True)
            copy.write_text(text)
        candidate = self.lib.relative_to(self.recreate)
        build = subprocess.run(["make", f"CAND={candidate}", *variables, str(candidate)], cwd=self.recreate,
                               capture_output=True, text=True)
        return build.returncode == 0 and self.lib.exists()

    def _build_target(self, path, text):
        """the project's target build into this slot, `path` replaced by `text` (None: unchanged)"""
        options = []
        if path is not None:
            relative = path.relative_to(self.recreate)
            copy = self.dir / relative
            if path.suffix == ".h":
                shutil.copytree(path.parent, copy.parent)
                options = ["--include", str(copy.parent)]
            else:
                copy.parent.mkdir(parents=True, exist_ok=True)
                options = ["--source", f"{relative}={copy}"]
            copy.write_text(text)
        build = subprocess.run([sys.executable, self.target.build, "--build", str(self.dir), *options], cwd=self.recreate,
                               capture_output=True, text=True)
        return build.returncode == 0

    def run_cases(self, functions, cap, timeout, workers=1):
        """The outcome of the named functions' cases (the first `cap`, or all when 0; every function's when
        `functions` is None) on this slot's build: its .so, or with a target its program (dir_variable naming the
        slot). One worker: serial, one shard per function; more: xdist over that many, each generator's shards kept."""
        env = {**os.environ, "PYTHONDONTWRITEBYTECODE": "1", CASE_CAP_VARIABLE: str(cap)}
        if self.target is not None:
            env[self.target.dir_variable] = str(self.dir)
            suite, test = self.target.suite, self.target.test
        else:
            env[LIB_OVERRIDE_VARIABLE] = str(self.lib)
            suite, test = SUITE, "test_function"
        if workers == 1:
            env[SHARDS_VARIABLE] = "1"                 # the bare ids the selector names
            spread = ["-n0"]
        else:
            env.pop(SHARDS_VARIABLE, None)
            spread = ["-n", str(workers)]
        select = [f"{suite}::{test}"] if functions is None else \
            [suite, "-k", " or ".join(f"[{name}]" for name in functions)]
        # Its own process group: on a timeout the suite -- spinning in the C -- is killed with everything it
        # started, instead of being left to burn a core for ever.
        run = subprocess.Popen([sys.executable, "-m", "pytest", "-q", "-p", "no:cacheprovider", *spread, *select],
                               cwd=self.recreate, env=env, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, start_new_session=True)
        with RUNNING_LOCK:
            RUNNING.add(run)
            if STOPPING.is_set():
                _kill(run)
        try:
            output, _ = run.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            _kill(run)
            run.communicate()
            return TIMED_OUT
        except BaseException:                          # interrupted (SIGTERM, Ctrl-C) while waiting: take it down too
            _kill(run)
            raise
        finally:
            with RUNNING_LOCK:
                RUNNING.discard(run)
        result = outcome(run.returncode)
        if result == NOT_RUN:
            sys.stderr.write(output.decode(errors="replace")[-2000:])
        return result


def _interrupted(signum, frame):
    raise KeyboardInterrupt(f"signal {signum}")        # so `finally` kills the suites under way


def baseline(slot, functions, label, workers):
    """The unmutated cases' (first pass, full pass) times on `slot`'s build; refuses to go on unless they pass."""
    times = []
    for cap in (FIRST_PASS_CASES, 0):
        start = time.monotonic()
        result = slot.run_cases(functions, cap, timeout=None, workers=workers)
        if result != PASSED:
            sys.exit(f"mutate: the unmutated cases of {label}: {result}; nothing a mutant does could be judged against them")
        times.append(time.monotonic() - start)
    return times


def judge(slot, path, text, functions, timeouts, workers=1):
    """A mutant's outcome: built in `slot` with `path` holding `text`, judged by the functions' cases."""
    if not slot.build(path, text):
        return NO_BUILD                                # a mutant that does not compile is not a coverage hole
    first_timeout, all_timeout = timeouts
    result = slot.run_cases(functions, FIRST_PASS_CASES, first_timeout, workers)
    if result == PASSED:
        result = slot.run_cases(functions, 0, all_timeout, workers)
    if result == NOT_RUN:
        raise RuntimeError(f"{path.name}: the suite did not run the cases (see above)")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("sources", type=Path, nargs="+")
    parser.add_argument("--max", type=int, default=60)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--functions", help="comma-separated: mutate only these functions' bodies")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1, help="mutants run at once")
    parser.add_argument("--project", type=Path, help="the folder of the project.toml (and catalog.py) to bind, when "
                        "it is not this one: a second program verified from the same recreate/ (FMP's emblemes/); "
                        "sources, builds and suites stay relative to this directory")
    options = parser.parse_args()
    jobs = max(1, options.jobs)

    recreate = Path.cwd()
    bound = (recreate / options.project).resolve() if options.project else recreate
    sys.path[:0] = [str(KIT_PARENT), str(bound), str(recreate)]
    from recreate_kit import project
    project.load(bound)
    import catalog                                     # the bound project's

    paths = [(recreate / source).resolve() for source in options.sources]
    names = {path.name for path in paths}
    chosen = options.functions.split(",") if options.functions else None
    functions = chosen or [f.name for f in catalog.FUNCTIONS if f.source in names]
    originals = {path: path.read_text() for path in paths}
    candidates = [(path, number, new_line, what) for path in paths
                  for number, new_line, what in mutants(originals[path].splitlines(keepends=True))]
    if chosen:
        found = set()
        bodies = {path: body_lines(originals[path].splitlines(keepends=True), chosen, found) for path in paths}
        if set(chosen) - found:
            parser.error(f"--functions: no definition of {sorted(set(chosen) - found)} in the files given")
        judged = catalog_names(catalog.FUNCTIONS, chosen)
        functions = judged or functions
        candidates = [c for c in candidates if c[0].suffix == ".h" or c[1] in bodies[c[0]]]
    random.Random(options.seed).shuffle(candidates)
    possible, candidates = len(candidates), candidates[:options.max]
    signal.signal(signal.SIGTERM, _interrupted)

    # a header's constants reach functions in other files: judge its mutants by every function (None), over xdist
    plans = {path: (None, jobs) if path.suffix == ".h" else (functions, 1) for path in paths}
    target = project.current().batch.target
    slots = [Slot(recreate, project.current().lib.name, index, target) for index in range(jobs)]
    free = SimpleQueue()
    for slot in slots:
        free.put(slot)

    def mutated(candidate):
        path, number, new_line, _ = candidate
        lines = originals[path].splitlines(keepends=True)
        return "".join(lines[:number] + [new_line] + lines[number + 1:])

    def judge_in_a_free_slot(index):
        path = candidates[index][0]
        slot = free.get()
        try:
            group, workers = plans[path]
            return judge(slot, path, mutated(candidates[index]), group, timeouts[path], workers)
        finally:
            free.put(slot)

    outcomes, timeouts = {}, {}                        # candidate index -> outcome; path -> pass timeouts
    pool = ThreadPoolExecutor(max_workers=jobs)
    start = time.monotonic()
    try:
        measured = {}                                  # (functions, workers) -> pass timeouts
        for path in dict.fromkeys(c[0] for c in candidates):
            if not slots[0].build(path, originals[path]):
                sys.exit(f"mutate: {path.name} unchanged does not build the variant way (build/mutate): every mutant "
                         "would be a 'did not compile' kill")
            group, workers = plans[path]
            key = (tuple(group or ()), workers)
            if key not in measured:
                label = "every catalog function" if group is None else ", ".join(group)
                times = baseline(slots[0], group, label, workers)
                measured[key] = [max(TIMEOUT_FLOOR_SECONDS, TIMEOUT_FACTOR * seconds) for seconds in times]
                print(f"baseline {label}: {times[0]:.0f} s first pass, {times[1]:.0f} s all cases", flush=True)
            timeouts[path] = measured[key]

        def report(index, result):
            outcomes[index] = result
            if result == PASSED:
                path, number, new_line, what = candidates[index]
                print(f"  survivor: {path.name}:{number + 1}: {what}: {new_line.strip()}", flush=True)
            if len(outcomes) % 10 == 0 or len(outcomes) == len(candidates):
                print(f"  {len(outcomes)}/{len(candidates)} mutants judged, {time.monotonic() - start:.0f} s", flush=True)

        sources = [index for index, c in enumerate(candidates) if c[0].suffix != ".h"]
        headers = [index for index, c in enumerate(candidates) if c[0].suffix == ".h"]
        for index, result in zip(sources, pool.map(judge_in_a_free_slot, sources)):
            report(index, result)
        for index in headers:                          # one at a time: each spreads its suite over every core
            report(index, judge_in_a_free_slot(index))
    finally:
        pool.shutdown(wait=False, cancel_futures=True)
        with RUNNING_LOCK:
            STOPPING.set()
            for run in RUNNING:
                _kill(run)
        pool.shutdown(wait=True)
        shutil.rmtree(recreate / "build" / "mutate", ignore_errors=True)

    survivors = [f"{path.name}:{number + 1}: {what}: {new_line.strip()}"
                 for index, (path, number, new_line, what) in enumerate(candidates) if outcomes[index] == PASSED]
    unusual = Counter(result for result in outcomes.values() if result not in (PASSED, FAILED))
    detail = "".join(f"; {count} {result}" for result, count in sorted(unusual.items()))
    print(f"{', '.join(sorted(names))}: {len(candidates) - len(survivors)}/{len(candidates)} mutants killed "
          f"({possible} possible{detail})")
    for line in survivors:
        print("  SURVIVED", line)
    return 1 if survivors else 0


if __name__ == "__main__":
    sys.exit(main())
