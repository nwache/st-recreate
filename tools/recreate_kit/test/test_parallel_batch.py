"""The pieces that let the batch loop use every core: a slow function's cases split over pytest items (cases.shard_plan,
suite.py), a candidate .so other than project.toml's (project.RECREATE_LIB), and a variant build that swaps one source
for a copy (kit.mk's EXCLUDE_SRC), which batch/mutate.py builds each concurrent mutant with; and mutate.py's verdicts
(a slot's build, a suite run's outcome, the baseline that must pass), driven on a throwaway project.

A wrong shard plan is quiet: a case no shard runs is a case never compared. A variant build that kept the original
source beside the copy would not link (two definitions) or, worse, one that dropped neither would test the original
and let every mutant survive.

Needs no bound project: `cases` imports the project's catalog, so a stand-in module is registered (as
test_register_glue.py does); the make probes build a throwaway project (skipped without make and a C compiler).
"""
import os
import shutil
import subprocess
import sys
import time
import types
from pathlib import Path

import pytest

KIT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(KIT.parent))                              # tools/, for a run of this file alone
sys.modules.setdefault("catalog", types.ModuleType("catalog"))

from recreate_kit import project                                 # noqa: E402
from recreate_kit.batch import cases, mutate                     # noqa: E402

HAVE_BUILD = shutil.which("make") is not None and shutil.which("cc") is not None


def _generator(count, shards=1):
    return cases.Generator(make=None, count=count, poison=True, max_insns=cases.MAX_INSNS, shards=shards)


def test_an_unsharded_function_keeps_its_bare_id():
    assert cases.shard_plan("probe", _generator(10)) == [(0, 1, "probe")]


def test_a_sharded_function_gets_one_item_per_shard():
    assert cases.shard_plan("probe", _generator(10, shards=3)) == [
        (0, 3, "probe-1-of-3"), (1, 3, "probe-2-of-3"), (2, 3, "probe-3-of-3")]


@pytest.mark.parametrize("override, expected", [(1, 1), (4, 4), (50, 10)])
def test_the_override_wins_and_is_capped_at_the_case_count(override, expected):
    plan = cases.shard_plan("probe", _generator(10, shards=3), override)
    assert [shards for _, shards, _ in plan] == [expected] * expected
    assert plan[0][2] == ("probe" if expected == 1 else f"probe-1-of-{expected}")


@pytest.mark.parametrize("count, shards", [(1, 1), (7, 3), (48, 8), (60, 60)])
def test_every_case_number_falls_in_exactly_one_shard(count, shards):
    """suite.test_function runs case `number` in the shard `number % shards`"""
    owners = [[shard for shard, n, _ in cases.shard_plan("probe", _generator(count, shards)) if cases.in_shard(number, shard, n)]
              for number in range(count)]
    assert all(len(owner) == 1 for owner in owners)


@pytest.mark.parametrize("shards", [0, 11])
def test_a_shard_count_outside_one_to_count_is_refused(shards, monkeypatch):
    monkeypatch.setattr(cases.catalog, "BY_NAME", {"probe": object()}, raising=False)
    with pytest.raises(ValueError, match="must be 1..count"):
        cases.case("probe", count=10, shards=shards)


def _load_in_a_fresh_process(recreate, env):
    code = ("import sys; sys.path.insert(0, sys.argv[1]); from recreate_kit import project; "
            "print(project.load(sys.argv[2]).lib)")
    run = subprocess.run([sys.executable, "-c", code, str(KIT.parent), str(recreate)], env=env,
                         capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    return Path(run.stdout.strip())


def test_recreate_lib_replaces_the_project_toml_lib(tmp_path):
    (tmp_path / project.CONFIG_NAME).write_text('name = "probe"\nprg = "x.prg"\nnames = "names.txt"\n'
                                                'lib = "build/libprobe.so"\nload_base = 0x10000\nimage_size = 0x100000\n')
    env = {k: v for k, v in os.environ.items() if k != project.LIB_OVERRIDE_VARIABLE}
    assert _load_in_a_fresh_process(tmp_path, env) == tmp_path / "build" / "libprobe.so"
    env[project.LIB_OVERRIDE_VARIABLE] = "build/mutate/slot3/libprobe.so"
    assert _load_in_a_fresh_process(tmp_path, env) == tmp_path / "build" / "mutate" / "slot3" / "libprobe.so"


@pytest.mark.skipif(shutil.which("make") is None, reason="no make")
def test_exclude_src_swaps_a_source_for_its_copy(tmp_path):
    (tmp_path / "Makefile").write_text(f"KIT := {KIT}\nGAME := probe\ninclude $(KIT)/kit.mk\n")
    (tmp_path / "src").mkdir()
    for name in ("a.c", "b.c"):
        (tmp_path / "src" / name).write_text("int x;\n")
    (tmp_path / "copy" / "src").mkdir(parents=True)
    (tmp_path / "copy" / "src" / "a.c").write_text("int y;\n")

    def compile_line(*variables, target="build/libprobe.so"):
        run = subprocess.run(["make", "-n", f"CAND={target}", *variables, target], cwd=tmp_path,
                             capture_output=True, text=True)
        assert run.returncode == 0, run.stderr
        return next(line for line in run.stdout.splitlines() if " -shared " in line).split()

    normal = compile_line()
    assert "src/a.c" in normal and "src/b.c" in normal
    variant = compile_line("EXCLUDE_SRC=src/a.c", "EXTRA_SRC=copy/src/a.c", target="build/slot/libprobe.so")
    assert "src/a.c" not in variant and "copy/src/a.c" in variant and "src/b.c" in variant
    assert variant[variant.index("-o") + 1] == "build/slot/libprobe.so"


def test_mutate_mirrors_the_variable_names_it_cannot_import():
    assert (mutate.CASE_CAP_VARIABLE, mutate.SHARDS_VARIABLE, mutate.LIB_OVERRIDE_VARIABLE) == \
        (cases.CASE_CAP_VARIABLE, cases.SHARDS_VARIABLE, project.LIB_OVERRIDE_VARIABLE)


@pytest.mark.parametrize("returncode, expected", [(0, mutate.PASSED), (1, mutate.FAILED), (-11, mutate.CRASHED),
                                                  (2, mutate.BROKE), (3, mutate.BROKE), (4, mutate.NOT_RUN),
                                                  (5, mutate.NOT_RUN)])
def test_a_suite_exit_status_maps_to_its_outcome(returncode, expected):
    assert mutate.outcome(returncode) == expected


# ---- a throwaway project: src/a.c reaches include/k.h only through include/h.h -------------------------------
PROBE_SUITE = """import os, signal, time
import pytest
if os.environ.get("PROBE_MODE") == "broke":
    raise RuntimeError("a generator calling a crashed candidate at import")


@pytest.mark.parametrize("name", ["probe"])
def test_function(name):
    mode = os.environ["PROBE_MODE"]
    assert os.environ["RECREATE_MAX_CASES"] and os.environ["RECREATE_LIB"].endswith("libprobe.so")
    if mode == "fail":
        assert False
    if mode == "crash":
        os.kill(os.getpid(), signal.SIGSEGV)
    if mode == "hang":
        time.sleep(60)
"""


@pytest.fixture
def probe_project(tmp_path):
    (tmp_path / "Makefile").write_text(f"KIT := {KIT}\nGAME := probe\ninclude $(KIT)/kit.mk\n")
    for name, text in {"src/a.c": '#include "h.h"\nint original_f(void) { return K; }\n',
                       "src/b.c": "int g(void) { return 1; }\n",
                       "include/h.h": '#include "k.h"\n', "include/k.h": "#define K 1\n",
                       "test/test_catalog.py": PROBE_SUITE}.items():
        (tmp_path / name).parent.mkdir(exist_ok=True)
        (tmp_path / name).write_text(text)
    return tmp_path


def _symbols(lib):
    return subprocess.run(["nm", "-D", "--defined-only", str(lib)], capture_output=True, text=True).stdout


@pytest.mark.skipif(not HAVE_BUILD, reason="no make or C compiler")
def test_a_slot_builds_the_copy_and_not_the_original(probe_project):
    slot = mutate.Slot(probe_project, "libprobe.so", 0)
    source = probe_project / "src" / "a.c"
    assert slot.build(source, source.read_text().replace("original_f", "copy_f"))
    symbols = _symbols(slot.lib)
    assert "copy_f" in symbols and "original_f" not in symbols and " g\n" in symbols
    assert not slot.build(source, "#error the copy is compiled\n")
    assert source.read_text().startswith('#include "h.h"')             # the project's file is never written


@pytest.mark.skipif(not HAVE_BUILD, reason="no make or C compiler")
def test_a_header_copy_reaches_a_file_that_includes_it_indirectly(probe_project):
    slot = mutate.Slot(probe_project, "libprobe.so", 1)
    header = probe_project / "include" / "k.h"
    assert slot.build(header, header.read_text())
    assert not slot.build(header, "#error the header copy is compiled\n")
    assert slot.build()                                                 # and nothing replaced builds the normal sources


@pytest.mark.parametrize("mode, expected", [("pass", mutate.PASSED), ("fail", mutate.FAILED),
                                            ("crash", mutate.CRASHED), ("broke", mutate.BROKE)])
def test_a_suite_run_reports_its_outcome(probe_project, monkeypatch, mode, expected):
    monkeypatch.setenv("PROBE_MODE", mode)
    assert mutate.Slot(probe_project, "libprobe.so", 0).run_cases(["probe"], 30, timeout=60) == expected


def test_a_suite_past_its_timeout_is_killed_and_reported(probe_project, monkeypatch):
    monkeypatch.setenv("PROBE_MODE", "hang")
    start = time.monotonic()
    assert mutate.Slot(probe_project, "libprobe.so", 0).run_cases(["probe"], 0, timeout=2) == mutate.TIMED_OUT
    assert time.monotonic() - start < 30
    assert not mutate.RUNNING


@pytest.mark.parametrize("mode, expected", [("pass", mutate.PASSED), ("fail", mutate.FAILED)])
def test_a_header_run_takes_the_whole_suite_over_xdist(probe_project, monkeypatch, mode, expected):
    """a header mutant's run: every function (None), spread over workers"""
    monkeypatch.setenv("PROBE_MODE", mode)
    assert mutate.Slot(probe_project, "libprobe.so", 0).run_cases(None, 0, timeout=120, workers=2) == expected


def test_a_selector_that_matches_nothing_is_not_a_kill(probe_project, monkeypatch):
    monkeypatch.setenv("PROBE_MODE", "pass")
    assert mutate.Slot(probe_project, "libprobe.so", 0).run_cases(["absent"], 0, timeout=60) == mutate.NOT_RUN


@pytest.mark.parametrize("mode", ["fail", "broke"])
def test_the_run_stops_when_the_unmutated_cases_do_not_pass(probe_project, monkeypatch, mode):
    monkeypatch.setenv("PROBE_MODE", mode)
    with pytest.raises(SystemExit, match="unmutated cases of probe"):
        mutate.baseline(mutate.Slot(probe_project, "libprobe.so", 0), ["probe"], "probe", workers=1)


# ---- a target project (project.toml [batch.target]): its "program" is its sources and headers concatenated --------
PROBE_TARGET_BUILD = """import argparse, pathlib, sys
parser = argparse.ArgumentParser()
parser.add_argument("--build", type=pathlib.Path)
parser.add_argument("--source", action="append", default=[])
parser.add_argument("--include", action="append", default=[])
options = parser.parse_args()
replaced = dict(pair.split("=", 1) for pair in options.source)
text = "".join(pathlib.Path(replaced.get(str(path), path)).read_text() for path in sorted(pathlib.Path("src").glob("*.c")))
for folder in [*options.include, "include"]:
    text += (pathlib.Path(folder) / "k.h").read_text()
if "#error" in text:
    sys.exit("the build refuses it")
options.build.mkdir(parents=True, exist_ok=True)
(options.build / "PROGRAM").write_text(text)
"""
PROBE_TARGET_SUITE = """import os, pathlib
import pytest


@pytest.mark.parametrize("name", ["probe"])
def test_target_function(name):
    assert "RECREATE_LIB" not in os.environ and os.environ["RECREATE_MAX_CASES"]
    assert "original_f" in (pathlib.Path(os.environ["PROBE_DIR"]) / "PROGRAM").read_text()
"""
PROBE_TARGET = types.SimpleNamespace(build="build_target.py", suite="test/test_target.py", test="test_target_function",
                                     dir_variable="PROBE_DIR")


@pytest.fixture
def target_project(probe_project):
    (probe_project / "build_target.py").write_text(PROBE_TARGET_BUILD)
    (probe_project / "test" / "test_target.py").write_text(PROBE_TARGET_SUITE)
    return probe_project


def test_a_target_slot_builds_the_copy_and_not_the_original(target_project):
    slot = mutate.Slot(target_project, "libprobe.so", 0, PROBE_TARGET)
    source = target_project / "src" / "a.c"
    assert slot.build(source, source.read_text().replace("original_f", "copy_f"))
    program = (slot.dir / "PROGRAM").read_text()
    assert "copy_f" in program and "original_f" not in program and "int g(void)" in program
    assert not slot.lib.exists()                                        # no host library for a target mutant
    assert not slot.build(source, "#error the copy is compiled\n")
    assert "original_f" in source.read_text()                           # the project's file is never written


def test_a_target_header_copy_is_searched_first(target_project):
    slot = mutate.Slot(target_project, "libprobe.so", 1, PROBE_TARGET)
    header = target_project / "include" / "k.h"
    assert slot.build(header, "#define K 2\n")
    assert (slot.dir / "PROGRAM").read_text().endswith("#define K 2\n#define K 1\n")
    assert not slot.build(header, "#error the header copy is compiled\n")


@pytest.mark.parametrize("replace, expected", [(False, mutate.PASSED), (True, mutate.FAILED)])
def test_a_target_suite_runs_against_the_slots_program(target_project, replace, expected):
    """the suite is the target's, it finds the slot's program through dir_variable, and the host library is not named"""
    slot = mutate.Slot(target_project, "libprobe.so", 0, PROBE_TARGET)
    source = target_project / "src" / "a.c"
    assert slot.build(source, source.read_text().replace("original_f", "copy_f") if replace else source.read_text())
    assert slot.run_cases(["probe"], 30, timeout=60) == expected
