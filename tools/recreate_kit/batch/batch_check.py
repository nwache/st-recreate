#!/usr/bin/env python3
"""A batch's checks in one run, printing only what needs reading: failures, mutation survivors, timings.

    make batch ARGS="src/panels.c:draw_a,draw_b src/text.c:draw_c [--max 40] [--smoke] [--project DIR]"

Runs, in order, stopping at the first failure: `make status` (the STATUS.md catalog table regenerated),
`make test`, `make splice` (when the project's Makefile has it and make test is not already the target build:
project.toml [batch.target]), then mutate.py --functions on each
FILE:FUNCTIONS group (a group of a file's functions, file-static helpers included), and with --smoke the
project's smoke script (project.toml [batch] smoke). The full output of every step goes to
build/batch_check.log; the summary names each step's result and wall time. Run from a project's recreate/
directory (kit.mk's `batch` target does).
"""
import argparse
import re
import subprocess
import sys
import time
from pathlib import Path

RECREATE = Path.cwd()
LOG = RECREATE / "build" / "batch_check.log"
PYTHON = sys.executable
MUTATE = str(Path(__file__).resolve().with_name("mutate.py"))
# --project DIR (mutate.py's): another project.toml than this directory's, a second program of the same recreate/. Read
# here, before the import binds the kit, by argparse itself (no abbreviations; the last one given), as main reads it
PROJECT_OPTION = "--project"
_project = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
_project.add_argument(PROJECT_OPTION, type=Path)
BOUND = (RECREATE / (_project.parse_known_args()[0].project or ".")).resolve()
sys.path[:0] = [str(Path(__file__).resolve().parents[2]), str(RECREATE)]
from recreate_kit import project  # noqa: E402
project.load(BOUND)
SHOWN_FAILURE_LINES = 12
STOP_GRACE_SECONDS = 120              # mutate.py waits for its slots' builds before it exits
MUTATE_TIMEOUT_SECONDS = 4 * 3600    # its pass timeouts follow the cases' cost: a slow function's mutants take long
STATUS_TIMEOUT_SECONDS = 60
SUITE_TIMEOUT_SECONDS = 3 * 3600     # make test / make splice: a large project's run with the case cache cold takes ~30 min,
                                     # one with no cache ~2 h; a hung run is caught by watching `make progress`, not by this
SMOKE_TIMEOUT_SECONDS = 30 * 60      # the Hatari run (~5 min)


def run(log, label, command, timeout):
    start = time.monotonic()
    step = subprocess.Popen(command, cwd=RECREATE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        output, _ = step.communicate(timeout=timeout)
        code = step.returncode
    except subprocess.TimeoutExpired:
        step.terminate()                     # SIGTERM first: mutate.py then kills the suites it started
        try:
            output, _ = step.communicate(timeout=STOP_GRACE_SECONDS)
        except subprocess.TimeoutExpired:
            step.kill()
            output, _ = step.communicate()
        output, code = (output or "") + "\ntimed out", 1
    log.write(f"===== {label} (exit {code})\n{output}\n")
    return code, output, time.monotonic() - start


def has_target(name):
    """the project's Makefile defines `name` (make -q exits 2 for an unknown target, 0 or 1 otherwise)"""
    probe = subprocess.run(["make", "-q", name], cwd=RECREATE, capture_output=True, text=True)
    return "No rule to make target" not in probe.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0], allow_abbrev=False)
    parser.add_argument("groups", nargs="*", help="FILE:FUNCTION,FUNCTION... to mutation-test")
    parser.add_argument("--max", type=int, default=40, help="mutants per group")
    parser.add_argument("--smoke", action="store_true", help="also run the Hatari smoke (~10 min)")
    parser.add_argument(PROJECT_OPTION, type=Path, help="mutate.py's: the project.toml folder to bind (FMP's emblemes/)")
    options = parser.parse_args()
    LOG.parent.mkdir(exist_ok=True)
    total, failed = time.monotonic(), False
    with open(LOG, "w") as log:
        steps = [("status table", ["make", "status"], STATUS_TIMEOUT_SECONDS), ("make test", ["make", "test"], SUITE_TIMEOUT_SECONDS)]
        if has_target("splice") and project.current().batch.target is None:   # with a target, make test is the splice
            steps.append(("make splice", ["make", "splice"], SUITE_TIMEOUT_SECONDS))
        for group in options.groups:
            source, _, functions = group.rpartition(":")
            if not source or not functions:
                parser.error(f"{group}: expected FILE:FUNCTION[,FUNCTION...]")
            bound = [PROJECT_OPTION, str(options.project)] if options.project else []
            steps.append((f"mutate {group}", [PYTHON, MUTATE, source, "--functions", functions, "--max", str(options.max),
                                              *bound], MUTATE_TIMEOUT_SECONDS))
        if options.smoke:
            smoke = project.current().batch.smoke
            if not smoke:
                parser.error("--smoke: project.toml's [batch] table names no smoke script")
            steps.append(("smoke", [PYTHON, smoke], SMOKE_TIMEOUT_SECONDS))
        for label, command, timeout in steps:
            code, output, seconds = run(log, label, command, timeout)
            lines = output.strip().splitlines()
            if label.startswith("mutate"):
                verdict = next((line for line in lines if "mutants killed" in line), None)
                print(f"{label:48s} {seconds:6.0f} s  {verdict or 'FAILED: no verdict (see the log)'}")
                failed = failed or verdict is None
                for line in lines:
                    if line.strip().startswith("SURVIVED"):
                        print("    " + line.strip())
                continue
            summary = next((line for line in reversed(lines) if re.search(r"passed|failed|PASS|FAIL|exit", line)), "")
            print(f"{label:48s} {seconds:6.0f} s  {'ok' if code == 0 else 'FAILED'}  {summary.strip()[:90]}")
            if code:
                for line in [line for line in lines if line.startswith(("E ", "FAILED", "   FAIL", "error"))][:SHOWN_FAILURE_LINES]:
                    print("    " + line[:200])
                failed = True
                break
    print(f"{'total':48s} {time.monotonic() - total:6.0f} s  (full output: {LOG.relative_to(RECREATE)})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
