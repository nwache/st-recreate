#!/usr/bin/env python3
"""Live progress of a long suite's items, what each case cost, and the split into items that keeps every core busy.

    python -m recreate_kit.batch.progress [build/progress]     # from recreate/: what runs, what is left, an estimate
    make progress                                              # the same, from a project that defines it

A suite opts in by setting RECREATE_PROGRESS_DIR (FMP's Makefile does, for make test). Each item then keeps one line
in <dir>/items/<test id>: its state (drawing its cases, running them, done), the cases done of its total, its time
so far and the part of it spent running cases (what an estimate of the rest goes by). `items/` belongs to one run
(the Makefile clears it); `items/plan` lists every item the suite collected with its estimated cost, so the monitor can
count what has not started.

<dir>/times/<test id> keeps what each of an item's cases cost, one `case-number seconds` line per case, across runs
(drawing is left out: the case cache makes that a one-off). plan_items() splits a function's cases into items from
them: as many items as keep each near ITEM_BUDGET_SECONDS, the cases dealt longest first to the least loaded item, so
one heavy case does not share an item with other heavy ones (FMP's play_turn: its cases cost from seconds to minutes,
and a round-robin split left one item running ten minutes after the others). One function's 200 slow cases in one item
left seven cores idle for two hours (FMP, 2026-12-07). A function never measured keeps its generator's own `shards`,
split round-robin; a fresh checkout measures every function cheaply with RECREATE_MAX_CASES=3 (the first three cases
each, the rest estimated at their mean) before its first full run.

Without RECREATE_PROGRESS_DIR nothing is written (mutate.py's slot runs).
"""
import math
import os
import sys
import time
from pathlib import Path

DIR_VARIABLE = "RECREATE_PROGRESS_DIR"
ITEM_BUDGET_SECONDS = 90          # an item's expected run: short enough that the last ones finish close together
DRAWING, RUNNING, DONE = "drawing", "running", "done"


def folder():
    """the progress directory the suite was given, or None"""
    value = os.environ.get(DIR_VARIABLE)
    return Path(value) if value else None


def _write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    partial = path.with_name(f".{path.name}.{os.getpid()}")
    partial.write_text(text)
    partial.replace(path)                         # the monitor never reads half a line


def write_plan(items):
    """items: [(test id, cases, estimated seconds or None)], every item the suite collected"""
    where = folder()
    if where is not None:
        _write(where / "items" / "plan", "".join(f"{test_id} {count} {'-' if est is None else f'{est:.1f}'}\n"
                                                 for test_id, count, est in items))


class Item:
    """one item's progress line; a no-op without a progress directory"""

    def __init__(self, test_id, total):
        self.where = folder()
        self.test_id, self.total, self.done = test_id, total, 0
        self.start = self.running_since = self.case_since = time.monotonic()
        self.costs = {}                               # case number -> seconds
        self._show(DRAWING)

    def drawn_so_far(self, count, limit):
        """its function's stream is being drawn: `count` of the `limit` it asks for (the cases of every shard)"""
        self.done, self.total = count, limit
        self._show(DRAWING)

    def running(self, total):
        """its cases are drawn (`total` of them in this item): the run starts"""
        self.done, self.total = 0, total
        self.running_since = self.case_since = time.monotonic()
        self._show(RUNNING)

    def case_done(self, number):
        """case `number` (its place in the function's stream) has run"""
        now = time.monotonic()
        self.costs[number], self.case_since = now - self.case_since, now
        self.done += 1
        self._show(RUNNING)

    def finish(self):
        self._show(DONE)
        if self.where is not None and self.costs:
            _write(self.where / "times" / self.test_id, "".join(f"{n} {s:.3f}\n" for n, s in sorted(self.costs.items())))

    def _show(self, state):
        if self.where is not None:
            now = time.monotonic()
            _write(self.where / "items" / self.test_id, f"{state} {self.done} {self.total} {now - self.start:.1f} "
                                                         f"{now - self.running_since if state != DRAWING else 0:.1f}\n")


def item_id(name, number, items):
    """the pytest id of item `number` (from 0) of a function split into `items`: the bare name when there is one
    (mutate.py selects by `[name]`), `name-k-of-n` otherwise -- the one spelling the suites and _of_function share"""
    return name if items == 1 else f"{name}-{number + 1}-of-{items}"


def _of_function(name, file_name):
    """is `file_name` an item of function `name` (item_id's spelling): its bare id, or `name-k-of-n`?"""
    rest = file_name[len(name):]
    return file_name == name or (file_name.startswith(name + "-") and "-of-" in rest
                                 and all(part.isdigit() for part in rest[1:].split("-of-")))


def case_costs(where, name):
    """{case number: seconds} measured for function `name`, the newest measure of each case winning"""
    costs = {}
    paths = [p for p in (where / "times").glob(f"{name}*") if _of_function(name, p.name)] if where is not None else []
    for path in sorted(paths, key=lambda p: p.stat().st_mtime):
        try:
            pairs = [line.split() for line in path.read_text().splitlines() if line.strip()]
            costs.update({int(number): float(seconds) for number, seconds in pairs})
        except (OSError, ValueError):
            continue
    return costs


def plan_items(where, name, own, count):
    """[(case numbers, estimated seconds or None)]: function `name`'s first `count` cases split into items. With
    measured costs: as many items as keep each near ITEM_BUDGET_SECONDS (never fewer than the generator's `own`, never
    more than the cases), the cases dealt longest first to the least loaded item, an unmeasured case estimated at the
    measured ones' mean. Without: `own` items, round-robin (case k in item k mod own), no estimate."""
    costs = case_costs(where, name)          # none without a progress directory: a deterministic round-robin split
    measured = [costs[n] for n in range(count) if n in costs]
    if not measured or count == 0:
        items = max(1, min(own, count or 1))
        return [(list(range(item, count, items)), None) for item in range(items)]
    mean = sum(measured) / len(measured)
    estimate = {n: costs.get(n, mean) for n in range(count)}
    items = max(1, min(count, max(own, math.ceil(sum(estimate.values()) / ITEM_BUDGET_SECONDS))))
    bins = [[[], 0.0] for _ in range(items)]
    for number in sorted(range(count), key=lambda n: (-estimate[n], n)):
        lightest = min(bins, key=lambda b: b[1])
        lightest[0].append(number)
        lightest[1] += estimate[number]
    return [(sorted(numbers), load) for numbers, load in bins if numbers]


def worksteal_order(items, workers):
    """`items` (heaviest first) reordered for pytest-xdist's work stealing (--dist worksteal): it hands worker k the k-th
    contiguous block of the list at the start (block sizes len // workers-left, in turn) and later steals from the ends
    of the queues. Dealt round-robin into those blocks, every worker starts on one of the heaviest items and the light
    ones sit at the ends, where a steal takes them; in the plain order the heaviest all queued on the first worker."""
    workers = max(1, min(workers, len(items)))
    sizes, left = [], len(items)
    for k in range(workers):
        sizes.append(left // (workers - k))
        left -= sizes[-1]
    blocks, worker = [[] for _ in range(workers)], 0
    for item in items:
        while len(blocks[worker]) == sizes[worker]:
            worker = (worker + 1) % workers
        blocks[worker].append(item)
        worker = (worker + 1) % workers
    return [item for block in blocks for item in block]


def xdist_workers():
    """the number of pytest-xdist workers this process belongs to (1 outside xdist)"""
    return int(os.environ.get("PYTEST_XDIST_WORKER_COUNT", "1"))


def report(where, cores=None):
    """the monitor's text for the run in `where`"""
    cores = cores or os.cpu_count() or 1
    items = where / "items"
    plan = {}
    if (items / "plan").is_file():
        for line in (items / "plan").read_text().splitlines():
            test_id, count, est = line.split()
            plan[test_id] = (int(count), None if est == "-" else float(est))
    states = {}
    for path in items.glob("*") if items.is_dir() else ():
        if path.name == "plan" or path.name.startswith("."):
            continue
        try:
            state, done, total, elapsed, run = path.read_text().split()
            since = 0.0 if state == DONE else max(0.0, time.time() - path.stat().st_mtime)   # the line is written
        except (OSError, ValueError):                                                       # only at a change
            continue
        states[path.name] = (state, int(done), int(total), float(elapsed) + since, float(run) + since)
    finished = [t for t, s in states.items() if s[0] == DONE]
    running = {t: s for t, s in states.items() if s[0] != DONE}
    pending = [t for t in plan if t not in states]
    lines = [f"{len(finished)}/{len(plan) or len(states)} items done, {len(running)} running, {len(pending)} not started"]
    left, longest, unknown = 0.0, 0.0, 0
    rows = []
    for test_id, (state, done, total, elapsed, run) in sorted(running.items(), key=lambda kv: -kv[1][3]):
        if state == RUNNING and done:
            remaining = run / done * (total - done)
            left, longest = left + remaining, max(longest, remaining)
            rows.append(f"  {test_id:40s} {done:5d}/{total:<5d} cases {elapsed:7.0f} s   ~{remaining:6.0f} s left")
        elif state == DRAWING and done:               # the draw's own pace: an estimate of the draw, not the run
            unknown += 1
            rows.append(f"  {test_id:40s} drawing {done:5d}/{total:<5d} {elapsed:7.0f} s   "
                        f"~{elapsed / done * (total - done):6.0f} s to draw")
        else:
            unknown += 1
            rows.append(f"  {test_id:40s} {state:>11s} {total:5d} cases {elapsed:7.0f} s")
    for test_id in pending:
        estimate = plan[test_id][1]
        if estimate is None:
            unknown += 1
        else:
            left += estimate
    if plan or running:
        guess = max(longest, left / cores)
        lines.append(f"estimated: ~{guess / 60:.0f} min left ({left / 60:.0f} core-min over {cores} cores)"
                     + (f", plus {unknown} items with no measured cost yet" if unknown else ""))
    return "\n".join(lines + rows)


def main():
    where = Path(sys.argv[1]) if len(sys.argv) > 1 else (folder() or Path("build/progress"))
    if not (where / "items").is_dir():
        sys.exit(f"{where}: no run's progress (a suite writes it when {DIR_VARIABLE} is set)")
    print(report(where))


if __name__ == "__main__":
    main()
