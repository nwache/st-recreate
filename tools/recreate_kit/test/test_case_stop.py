"""Pin a case's own stop (sched.h, "a CASE'S OWN STOP"; cases.STOP): the oracle's run ends at the PC the case names,
the candidate ends there by asking `sched_stop_at`, and a candidate that never stopped there is refused.

The routine is kit_smoke_project's STAGES_ENTRY: two byte stores, the second at STAGE_TWO. A case that stops at
STAGE_TWO is compared with STAGE_B still 0 on both sides; one that declares no stop runs both stores. What could
go quietly wrong is the refusal: a candidate asking at the wrong PC runs on past the oracle's stop, and the
diff (STAGE_B) is the only other witness -- a routine whose later stages write nothing new would pass. Hence the
explicit hit count, and the tests that it is cleared between cases.

Skips whole without the shared oracle or a C compiler (kit_smoke_project's convention); `cases` gets a stand-in
catalog module, as test_parallel_batch.py's does.
"""
import sys
import types

import pytest

from kit_smoke_project import STAGE_A, STAGE_A_SET, STAGE_B, STAGE_B_SET, STAGE_TWO, STAGES_ENTRY, bind

harness = bind()
sys.modules.setdefault("catalog", types.ModuleType("catalog"))   # `cases` imports a project's catalog; none here

from recreate_kit.batch import cases             # noqa: E402


def _stages(ask_at, **run_args):
    return harness.differential(STAGES_ENTRY, {}, lambda lib, buf: lib.g_stages(buf, ask_at), **run_args)


def test_without_a_stop_both_stores_run_on_both_sides():
    """The control: no stop declared, so sched_stop_at answers 0 even at the stop's own PC"""
    diffs, _ = _stages(STAGE_TWO)
    assert not diffs
    final, _, _ = harness.emu.run(harness.make_image(), STAGES_ENTRY)
    assert (final[STAGE_A], final[STAGE_B]) == (STAGE_A_SET, STAGE_B_SET)


def test_a_case_stop_ends_both_runs_before_the_second_store():
    diffs, _ = _stages(STAGE_TWO, case_stop=STAGE_TWO)
    assert not diffs
    image = harness.make_image()
    final, _, _ = harness.emu.run(image, STAGES_ENTRY, stop_pc=STAGE_TWO)
    assert (final[STAGE_A], final[STAGE_B]) == (STAGE_A_SET, 0), "the oracle ran past the stop"


def test_a_candidate_that_asks_at_another_pc_is_refused():
    """It runs on past the oracle's stop (STAGE_B written on one side only): refused by name, before the diff --
    after a case that did stop, so a hit count left over from it cannot answer for this one"""
    _stages(STAGE_TWO, case_stop=STAGE_TWO)
    with pytest.raises(AssertionError, match="never stopped there"):
        _stages(STAGES_ENTRY, case_stop=STAGE_TWO)


def test_a_stop_the_original_never_reaches_is_refused():
    """Its run returns first; compared anyway, the candidate cut short at its own ask would face the whole run"""
    with pytest.raises(RuntimeError, match="without reaching it"):
        _stages(STAGE_TWO, case_stop=STAGES_ENTRY - 2)


def test_the_attribution_pass_stops_too():
    """poison=True re-runs both sides: the re-run candidate must be armed with the same stop"""
    diffs, _ = _stages(STAGE_TWO, case_stop=STAGE_TWO, poison=True)
    assert not diffs


def test_a_candidate_without_the_stop_abi_is_refused_by_name(monkeypatch):
    monkeypatch.setattr(harness, "_has_case_stop", False)
    with pytest.raises(RuntimeError, match="exports no"):
        _stages(STAGE_TWO, case_stop=STAGE_TWO)


def test_a_stop_does_not_outlive_its_case():
    """A stop left armed would end the next case early, on the candidate's side alone"""
    _stages(STAGE_TWO, case_stop=STAGE_TWO)
    diffs, _ = _stages(STAGE_TWO)
    assert not diffs
    candidate = harness.candidate_image(harness.make_image())
    harness.arm_candidate()
    harness._lib.g_stages(candidate, STAGE_TWO)
    assert bytes(candidate)[STAGE_B] == STAGE_B_SET


def test_the_stop_travels_with_the_schedule_keys():
    """cases.split_schedule takes STOP out of the pokes and hands it to differential as case_stop"""
    pokes, schedule = cases.split_schedule({0x40000: b"\x01", cases.STOP: STAGE_TWO})
    assert pokes == {0x40000: b"\x01"} and schedule == {"case_stop": STAGE_TWO}
