"""The case cache (cases.drawn, project.toml [batch] case_cache): a generator's stream drawn once and read back, a
smaller limit served as a prefix, any change to what generation reads drawing afresh, no case drawn past the limit.

A stale cache is quiet: cases drawn for a generator that has since changed would keep testing the old cases. So the
fingerprint must move with the project's Python, and an opted-out project must never touch the cache.

Needs no bound project: `cases` imports the project's catalog, so a stand-in module is registered (as
test_parallel_batch.py does), and project.current() is replaced by a throwaway project in tmp_path.
"""
import importlib.util
import multiprocessing
import random
import sys
import time
import types
from pathlib import Path

import pytest

KIT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(KIT.parent))                              # tools/, for a run of this file alone
sys.modules.setdefault("catalog", types.ModuleType("catalog"))

from recreate_kit import project                                 # noqa: E402
from recreate_kit.batch import cases                             # noqa: E402

COUNT = 6


@pytest.fixture
def throwaway(tmp_path, monkeypatch):
    """a project dir with the files the fingerprint reads, bound in place of project.current()"""
    (tmp_path / "test").mkdir()
    (tmp_path / "bin").mkdir()
    for name in ("catalog.py", "test/gen_probe.py", project.CONFIG_NAME, "names.txt", "bin/PROGRAM.PRG", "bin/DATA.PAK",
                 "liboracle.so"):
        (tmp_path / name).write_text(name)
    config = types.SimpleNamespace(dir=tmp_path, names=tmp_path / "names.txt", prg=tmp_path / "bin" / "PROGRAM.PRG",
                                   batch=types.SimpleNamespace(case_cache=True))
    monkeypatch.setattr(project, "current", lambda: config)
    monkeypatch.setattr(cases, "ORACLE_LIBRARY", tmp_path / "liboracle.so")
    cases.generation_fingerprint.cache_clear()
    yield config
    cases.generation_fingerprint.cache_clear()


def _counting_generator(drawn_log):
    def make(rng, shift):
        for number in range(COUNT):
            drawn_log.append(number)
            yield [number, rng.randrange(1 << 16)], {0x60000 + shift: bytes([number])}
    return cases.Generator(make=make, count=COUNT, poison=True, max_insns=cases.MAX_INSNS, shards=1)


def test_a_cached_stream_is_drawn_once(throwaway):
    log = []
    generator = _counting_generator(log)
    first = cases.drawn("probe", generator, 1234, 0, COUNT)
    again = cases.drawn("probe", generator, 1234, 0, COUNT)
    assert first == again and len(first) == COUNT
    assert log == list(range(COUNT)), "the second call drew again"


def test_a_smaller_limit_reads_a_prefix(throwaway):
    log = []
    generator = _counting_generator(log)
    whole = cases.drawn("probe", generator, 1234, 0, COUNT)
    assert cases.drawn("probe", generator, 1234, 0, 2) == whole[:2]
    assert log == list(range(COUNT))


def test_seed_and_shift_are_streams_of_their_own(throwaway):
    generator = _counting_generator([])
    base = cases.drawn("probe", generator, 1234, 0, COUNT)
    assert cases.drawn("probe", generator, 4321, 0, COUNT) != base
    assert cases.drawn("probe", generator, 1234, 0x4000, COUNT)[0][1] == {0x64000: bytes([0])}


FINGERPRINTED = ("catalog.py", project.CONFIG_NAME, "names.txt", "bin/PROGRAM.PRG", "liboracle.so")


@pytest.mark.parametrize("changed", FINGERPRINTED + ("bin/DATA.PAK",))
def test_a_change_to_what_generation_reads_draws_afresh(throwaway, changed):
    """each input of the fingerprint, the game's data beside the program included"""
    log = []
    generator = _counting_generator(log)
    cases.drawn("probe", generator, 1234, 0, COUNT)
    (throwaway.dir / changed).write_text("changed")
    cases.generation_fingerprint.cache_clear()            # a new process: the fingerprint is read once per run
    cases.drawn("probe", generator, 1234, 0, COUNT)
    assert log == list(range(COUNT)) * 2


def test_an_unrelated_file_keeps_the_cache(throwaway):
    before = cases.generation_fingerprint()
    (throwaway.dir / "README.md").write_text("notes")
    (throwaway.dir / "src").mkdir()
    (throwaway.dir / "src" / "units.c").write_text("the C is not an input: no generator calls it")
    cases.generation_fingerprint.cache_clear()
    assert cases.generation_fingerprint() == before


def _project_generator(throwaway):
    """a generator whose module lives in the project: test/gen_probe.py, importing test/helper.py, which imports
    test/deeper.py (inside a function, as gen_batch80 imports gen_batch7)"""
    (throwaway.dir / "test" / "gen_probe.py").write_text("import helper\nimport os\n\ndef make(rng, shift):\n"
                                                         "    yield from helper.cases(rng, shift)\n")
    (throwaway.dir / "test" / "helper.py").write_text("def cases(rng, shift):\n    from deeper import N\n"
                                                      "    for n in range(N):\n        yield [n], {}\n")
    (throwaway.dir / "test" / "deeper.py").write_text("N = 6\n")
    (throwaway.dir / "test" / "unrelated.py").write_text("X = 1\n")
    spec = importlib.util.spec_from_file_location("gen_probe_module", throwaway.dir / "test" / "gen_probe.py")
    module = importlib.util.module_from_spec(spec)
    sys.path.insert(0, str(throwaway.dir / "test"))
    try:
        spec.loader.exec_module(module)
    finally:
        sys.path.remove(str(throwaway.dir / "test"))
    return cases.Generator(make=module.make, count=COUNT, poison=True, max_insns=cases.MAX_INSNS, shards=1)


def test_project_imports_follows_the_project_modules_only(throwaway):
    _project_generator(throwaway)
    found = {path.name for path in cases.project_imports(throwaway.dir / "test" / "gen_probe.py",
                                                         [throwaway.dir / "test", throwaway.dir])}
    assert found == {"gen_probe.py", "helper.py", "deeper.py"}         # not os, not unrelated.py


@pytest.mark.parametrize("changed, redraws", [("test/deeper.py", True), ("test/helper.py", True),
                                              ("test/gen_probe.py", True), ("test/unrelated.py", False)])
def test_a_generator_is_keyed_on_the_modules_it_imports(throwaway, changed, redraws):
    """an edit to a module the generator reads (through an import of an import) redraws it; one to any other
    project module does not"""
    generator = _project_generator(throwaway)
    key = cases.generation_fingerprint(cases._source_file(generator))
    (throwaway.dir / changed).write_text((throwaway.dir / changed).read_text() + "# edited\n")
    cases.generation_fingerprint.cache_clear()
    assert (cases.generation_fingerprint(cases._source_file(generator)) != key) == redraws


def test_a_kit_module_that_does_not_build_cases_keeps_the_cache(throwaway, monkeypatch, tmp_path_factory):
    """the batch loop's runners and reports (NOT_GENERATION) are not in the key; the case builders are"""
    kit = tmp_path_factory.mktemp("kit")
    for relative in ("batch/cases.py", "batch/progress.py"):
        (kit / relative).parent.mkdir(parents=True, exist_ok=True)
        (kit / relative).write_text(relative)
    monkeypatch.setattr(cases, "KIT_DIR", kit)
    before = cases.generation_fingerprint()
    (kit / "batch" / "progress.py").write_text("edited")
    cases.generation_fingerprint.cache_clear()
    assert cases.generation_fingerprint() == before
    (kit / "batch" / "cases.py").write_text("edited")
    cases.generation_fingerprint.cache_clear()
    assert cases.generation_fingerprint() != before


def test_the_fingerprint_is_read_once_per_process(throwaway):
    before = cases.generation_fingerprint()
    (throwaway.dir / "catalog.py").write_text("changed")
    assert cases.generation_fingerprint() == before
    cases.generation_fingerprint.cache_clear()
    assert cases.generation_fingerprint() != before


def test_a_small_limit_draws_no_further_and_a_larger_one_extends(throwaway):
    """the splice test's 40 of a longer stream (or mutate.py's capped first pass): nothing past the limit is drawn --
    a later case may never come at that shift -- and a later, larger request draws the stream again to its limit"""
    log = []
    generator = _counting_generator(log)
    assert len(cases.drawn("probe", generator, 1234, 0, 2)) == 2
    assert log == [0, 1]
    assert len(cases.drawn("probe", generator, 1234, 0, 2)) == 2 and log == [0, 1]       # served from the cache
    assert len(cases.drawn("probe", generator, 1234, 0, COUNT)) == COUNT
    assert log == [0, 1] + list(range(COUNT))


def test_an_ended_stream_is_not_drawn_again(throwaway):
    """a generator that yields fewer than asked (none at a shift it cannot honour) is recorded as ended"""
    log = []
    generator = _counting_generator(log)
    assert len(cases.drawn("probe", generator, 1234, 0, COUNT + 5)) == COUNT
    assert len(cases.drawn("probe", generator, 1234, 0, COUNT + 5)) == COUNT
    assert log == list(range(COUNT))


def test_the_cached_stream_is_the_drawn_one(throwaway):
    generator = _counting_generator([])
    assert cases.drawn("probe", generator, 1234, 0, COUNT) == list(generator.make(random.Random(1234), 0))


def test_a_damaged_cache_file_is_drawn_again(throwaway):
    log = []
    generator = _counting_generator(log)
    cases.drawn("probe", generator, 1234, 0, COUNT)
    (cached,) = (throwaway.dir / cases.CASE_CACHE_DIR).glob("*.pickle")
    cached.write_bytes(cached.read_bytes()[:5])
    assert len(cases.drawn("probe", generator, 1234, 0, COUNT)) == COUNT
    assert log == list(range(COUNT)) * 2


def _slow_draw(log_path, results, index):
    def make(rng, shift):
        with open(log_path, "a") as log:
            log.write("drawn\n")
        time.sleep(0.2)                                   # widen the race
        yield [rng.randrange(1 << 16)], {}
    generator = cases.Generator(make=make, count=1, poison=True, max_insns=cases.MAX_INSNS, shards=1)
    results[index] = cases.drawn("probe", generator, 99, 0, 1)


def test_concurrent_shards_draw_once(throwaway, tmp_path):
    """four processes after the same stream (a sharded function's items on xdist): the lock lets one draw"""
    context = multiprocessing.get_context("fork")         # the monkeypatched project carries over
    log_path = tmp_path / "draws.log"
    with context.Manager() as manager:
        results = manager.dict()
        workers = [context.Process(target=_slow_draw, args=(log_path, results, n)) for n in range(4)]
        for worker in workers:
            worker.start()
        for worker in workers:
            worker.join()
        assert all(worker.exitcode == 0 for worker in workers)
        assert len(set(map(repr, results.values()))) == 1
    assert log_path.read_text().count("drawn") == 1


def test_an_opted_out_project_never_caches(throwaway):
    throwaway.batch.case_cache = False
    log = []
    generator = _counting_generator(log)
    cases.drawn("probe", generator, 1234, 0, COUNT)
    cases.drawn("probe", generator, 1234, 0, COUNT)
    assert log == list(range(COUNT)) * 2
    assert not (throwaway.dir / cases.CASE_CACHE_DIR).exists()


def test_no_case_is_drawn_past_the_limit(throwaway):
    throwaway.batch.case_cache = False
    log = []
    cases.drawn("probe", _counting_generator(log), 1234, 0, 2)
    assert log == [0, 1]


def test_a_draw_reports_each_case_and_a_cache_read_none(throwaway):
    generator = _counting_generator([])
    seen = []
    cases.drawn("probe", generator, 1234, 0, 4, on_case=seen.append)
    assert seen == [1, 2, 3, 4]
    cases.drawn("probe", generator, 1234, 0, 4, on_case=seen.append)
    assert seen == [1, 2, 3, 4]                                   # read back: nothing drawn, nothing reported


def test_project_imports_follows_packages_and_relative_imports(tmp_path):
    (tmp_path / "scenes").mkdir()
    (tmp_path / "scenes" / "__init__.py").write_text("")
    (tmp_path / "scenes" / "board.py").write_text("from . import tiles\n")
    (tmp_path / "scenes" / "tiles.py").write_text("T = 1\n")
    (tmp_path / "gen.py").write_text("from scenes.board import x\nimport json\n")
    found = {path.relative_to(tmp_path).as_posix() for path in cases.project_imports(tmp_path / "gen.py", [tmp_path])}
    assert found == {"gen.py", "scenes/__init__.py", "scenes/board.py", "scenes/tiles.py"}
