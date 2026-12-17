"""The cycle profile: each catalog function's 68000 cycles on the original against the spliced C (`make profile`).

test_splice runs every case twice on Musashi, the original then the splice (`_run_both`); `emu.run` reports the cycles
of each run (regs["cycles"], the callees included). Loaded by atari/splice/conftest.py when FMP_CYCLE_PROFILE names a
directory, this plugin wraps both and appends one line per PASSING case to a file per xdist worker there:
[function, original cycles, spliced cycles, waits, case label]. `waits` marks a case whose cycles are not like for like:
a scheduled wait or input (the original arrives at its wait sites, the C polls memory: sched_target.c), an interrupt
entry, or a run stopped part-way (a case's stop, a halting function).

`python3 atari/splice/cycle_profile.py DIR` merges the files into DIR/report.txt: per function the case count, the
median case's C / original ratio and the median case's cycles on each side, ranked by the ratio; a `~` marks a function
with waiting cases. Green is not fast (docs/gotchas.md "Speed"): nothing here fails a test, it only measures.
"""
import json
import os
import statistics
import sys
from pathlib import Path

ENV = "FMP_CYCLE_PROFILE"
RUNS_PER_CASE = 2                 # _run_both: the original, then the splice
SLOW_RATIOS = (3, 2)              # the header counts the functions above these C / original ratios
WAITS_MARK = "~"


def install(directory):
    """wrap test_splice's emu.run and _run_both; each passing case's cycles appended to DIR/<worker>.jsonl"""
    import test_splice                                   # already imported by the collection
    if getattr(test_splice._run_both, "cycle_profiled", False):
        return                                           # installed once per process
    out = Path(directory)
    out.mkdir(parents=True, exist_ok=True)
    worker = os.environ.get("PYTEST_XDIST_WORKER", "main")
    sink = open(out / f"{worker}.jsonl", "a", buffering=1)
    run, run_both, cycles = test_splice.emu.run, test_splice._run_both, []

    def timed_run(*args, **kwargs):
        image, stack, regs = run(*args, **kwargs)
        cycles.append(regs["cycles"])
        return image, stack, regs

    def profiled_run_both(images, shift, function, args, pokes, label):
        cycles.clear()
        result = run_both(images, shift, function, args, pokes, label)   # a failing case raises: not recorded
        if len(cycles) == RUNS_PER_CASE:
            _, schedule = test_splice.cases.split_schedule(pokes)
            waits = bool(schedule or function.irq or function.stop)
            sink.write(json.dumps([function.name, *cycles, waits, label]) + "\n")
        return result

    profiled_run_both.cycle_profiled = True
    test_splice.emu.run, test_splice._run_both = timed_run, profiled_run_both


def report(directory):
    """DIR/*.jsonl merged and ranked, written to DIR/report.txt and returned"""
    per_function, waiting, unreadable = {}, set(), 0
    directory = Path(directory)
    for path in sorted(directory.glob("*.jsonl")):
        for line in path.read_text().splitlines():
            try:
                name, original, spliced, waits = json.loads(line)[:4]
            except ValueError:
                unreadable += 1                          # a worker killed mid-line
                continue
            per_function.setdefault(name, []).append((original, spliced))
            if waits:
                waiting.add(name)
    rows, no_original = [], []
    for name, pairs in per_function.items():
        ratios = [spliced / original for original, spliced in pairs if original]
        if not ratios:
            no_original.append(name)                     # the original ran no cycle: no ratio to rank
            continue
        rows.append((statistics.median(ratios), name, len(pairs), statistics.median(o for o, _ in pairs),
                     statistics.median(s for _, s in pairs)))
    rows.sort(reverse=True)
    ratios = [row[0] for row in rows]
    lines = [f"{len(rows)} functions, {sum(row[2] for row in rows)} passing cases; median C / original "
             + (f"{statistics.median(ratios):.2f}" if ratios else "-") + "; "
             + "; ".join(f"above {limit}x: {sum(r > limit for r in ratios)}" for limit in SLOW_RATIOS)]
    if no_original:
        lines.append("no original cycles (left out): " + ", ".join(sorted(no_original)))
    if unreadable:
        lines.append(f"{unreadable} unreadable lines skipped")
    lines += [f"{WAITS_MARK} = some cases wait, take an interrupt or stop part-way: their cycles are not like for like",
              "", f"{'ratio':>6}  {'cases':>5}  {'original':>11}  {'C':>11}  function (median case)"]
    lines += [f"{ratio:6.2f}  {count:5}  {original:11,.0f}  {spliced:11,.0f}  {name}{WAITS_MARK if name in waiting else ''}"
              for ratio, name, count, original, spliced in rows]
    text = "\n".join(lines) + "\n"
    directory.mkdir(parents=True, exist_ok=True)
    (directory / "report.txt").write_text(text)
    return text


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(f"usage: {sys.argv[0]} DIR   (the directory {ENV} named for the run)")
    sys.stdout.write(report(sys.argv[1]))
