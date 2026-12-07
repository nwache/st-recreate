"""batch/progress.py: an item's live line, the measured costs, the shard counts they ask for, and the monitor's text."""
import math
import os
import sys
from pathlib import Path

import pytest

KIT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(KIT.parent))                              # tools/, for a run of this file alone

from recreate_kit.batch import progress                          # noqa: E402


def _times(where, **items):
    """items: {test id: {case number: seconds}}"""
    (where / "times").mkdir(parents=True, exist_ok=True)
    for test_id, costs in items.items():
        (where / "times" / test_id).write_text("".join(f"{n} {seconds}\n" for n, seconds in costs.items()))


def test_nothing_is_written_without_a_progress_directory(tmp_path, monkeypatch):
    monkeypatch.delenv(progress.DIR_VARIABLE, raising=False)
    monkeypatch.chdir(tmp_path)
    item = progress.Item("f", 3)
    item.running(3)
    item.case_done(0)
    item.finish()
    progress.write_plan([("f", 3, None)])
    assert list(tmp_path.iterdir()) == []


def test_an_item_shows_its_state_and_records_its_cost(tmp_path, monkeypatch):
    monkeypatch.setenv(progress.DIR_VARIABLE, str(tmp_path))
    item = progress.Item("f-1-of-2", 4)
    assert (tmp_path / "items" / "f-1-of-2").read_text().split()[:3] == ["drawing", "0", "4"]
    item.running(2)
    item.case_done(3)
    assert (tmp_path / "items" / "f-1-of-2").read_text().split()[:3] == ["running", "1", "2"]
    item.case_done(7)
    item.finish()
    assert (tmp_path / "items" / "f-1-of-2").read_text().split()[0] == "done"
    assert set(progress.case_costs(tmp_path, "f")) == {3, 7}                # each case's own cost, by its number


def test_an_item_that_ran_no_case_records_no_cost(tmp_path, monkeypatch):
    monkeypatch.setenv(progress.DIR_VARIABLE, str(tmp_path))
    item = progress.Item("f", 4)
    item.finish()                                                 # failed while drawing: nothing measured
    assert not (tmp_path / "times").exists()


def test_case_costs_pool_a_functions_items_and_no_other_function(tmp_path):
    _times(tmp_path, **{"turn-1-of-2": {0: 1.0, 2: 3.0}, "turn-2-of-2": {1: 2.0}, "turn_loop": {0: 99.0},
                        "turn-x": {5: 99.0}})
    assert progress.case_costs(tmp_path, "turn") == {0: 1.0, 1: 2.0, 2: 3.0}
    assert progress.case_costs(tmp_path, "turn_loop") == {0: 99.0}
    assert progress.case_costs(tmp_path, "absent") == {}


def test_never_measured_keeps_the_generators_own_split_round_robin(tmp_path):
    assert progress.plan_items(tmp_path, "f", 3, 7) == [([0, 3, 6], None), ([1, 4], None), ([2, 5], None)]
    assert progress.plan_items(tmp_path, "f", 8, 2) == [([0], None), ([1], None)]


def test_cases_are_dealt_longest_first_to_the_lightest_item(tmp_path):
    """300 s of cases: four items under the 90 s budget; the two heavy cases land in different items"""
    _times(tmp_path, f={0: 80.0, 1: 80.0, 2: 40.0, 3: 40.0, 4: 30.0, 5: 30.0})
    plan = progress.plan_items(tmp_path, "f", 1, 6)
    assert len(plan) == 4
    assert sorted(n for numbers, _ in plan for n in numbers) == list(range(6))   # every case, once
    assert not any({0, 1} <= set(numbers) for numbers, _ in plan)
    assert max(load for _, load in plan) == 80.0


def test_an_unmeasured_case_counts_at_the_measured_mean(tmp_path):
    """calibration measured the first three; the other 97 are estimated at their mean (60 s): 6000 s, 67 items"""
    _times(tmp_path, f={0: 30.0, 1: 60.0, 2: 90.0})
    plan = progress.plan_items(tmp_path, "f", 1, 100)
    assert len(plan) == math.ceil(6000 / progress.ITEM_BUDGET_SECONDS)


def test_a_cheap_function_keeps_at_least_its_own_items(tmp_path):
    _times(tmp_path, f={n: 0.01 for n in range(100)})
    assert len(progress.plan_items(tmp_path, "f", 4, 100)) == 4


def test_the_report_counts_and_estimates(tmp_path, monkeypatch):
    monkeypatch.setenv(progress.DIR_VARIABLE, str(tmp_path))
    progress.write_plan([("a", 10, 100.0), ("b", 10, 400.0), ("c", 4, None)])
    done = progress.Item("a", 10)
    done.running(10)
    done.finish()
    running = progress.Item("b", 10)
    running.running(10)
    text = progress.report(tmp_path, cores=2)
    assert text.startswith("1/3 items done, 1 running, 1 not started")
    assert "plus 2 items with no measured cost yet" in text      # b has run no case yet, c was never measured


def test_a_draw_shows_its_count_then_the_run_starts_from_zero(tmp_path, monkeypatch):
    monkeypatch.setenv(progress.DIR_VARIABLE, str(tmp_path))
    item = progress.Item("f", 5)
    item.drawn_so_far(3, 10)
    assert (tmp_path / "items" / "f").read_text().split()[:3] == ["drawing", "3", "10"]
    assert "drawing     3/10" in progress.report(tmp_path)
    item.running(5)
    assert (tmp_path / "items" / "f").read_text().split()[:3] == ["running", "0", "5"]


@pytest.mark.parametrize("count, workers", [(10, 3), (8, 8), (3, 8), (100, 7), (1, 1)])
def test_worksteal_order_starts_every_worker_on_a_heavy_item(count, workers):
    items = list(range(count))                                  # 0 the heaviest
    ordered = progress.worksteal_order(items, workers)
    assert sorted(ordered) == items                             # every item, once
    starts, at, left = [], 0, count                             # xdist's own split: len // workers-left, in turn
    for k in range(min(workers, count)):
        size = left // (min(workers, count) - k)
        starts.append(ordered[at])
        at, left = at + size, left - size
    assert sorted(starts) == list(range(min(workers, count)))   # the heaviest ones, one per worker


class _Clock:
    """a monotonic clock the test moves by hand"""

    def __init__(self):
        self.now = 1000.0

    def __call__(self):
        return self.now


def test_each_case_costs_its_own_time_drawing_left_out(tmp_path, monkeypatch):
    monkeypatch.setenv(progress.DIR_VARIABLE, str(tmp_path))
    clock = _Clock()
    monkeypatch.setattr(progress.time, "monotonic", clock)
    item = progress.Item("f", 2)
    clock.now += 50                                               # drawing: not a case's cost
    item.running(2)
    clock.now += 3
    item.case_done(4)
    clock.now += 7
    item.case_done(9)
    item.finish()
    assert progress.case_costs(tmp_path, "f") == {4: 3.0, 9: 7.0}


def test_the_newest_measure_of_a_case_wins(tmp_path):
    """an old plan's item files stay beside the new plan's: the later one's cost counts"""
    _times(tmp_path, **{"f-1-of-2": {0: 100.0, 1: 5.0}, "f-1-of-3": {0: 2.0}})
    os.utime(tmp_path / "times" / "f-1-of-2", (1, 1))
    os.utime(tmp_path / "times" / "f-1-of-3", (2, 2))
    assert progress.case_costs(tmp_path, "f") == {0: 2.0, 1: 5.0}


def test_the_estimate_counts_what_runs_and_what_waits(tmp_path, monkeypatch):
    """b: 2 of 10 cases in 20 s, so 80 s left; c: not started, 160 s: 240 s over 2 cores is 2 min, more than b's 80 s"""
    monkeypatch.setenv(progress.DIR_VARIABLE, str(tmp_path))
    clock = _Clock()
    monkeypatch.setattr(progress.time, "monotonic", clock)
    monkeypatch.setattr(progress.time, "time", lambda: (tmp_path / "items" / "b").stat().st_mtime)   # just written
    progress.write_plan([("b", 10, 100.0), ("c", 8, 160.0)])
    item = progress.Item("b", 10)
    item.running(10)
    clock.now += 10
    item.case_done(0)
    clock.now += 10
    item.case_done(1)
    text = progress.report(tmp_path, cores=2)
    assert "~    80 s left" in text
    assert "~2 min left (4 core-min over 2 cores)" in text
