"""The release's planners choose what the original's do: src/ai_tactics.c skips searches and graphs no plan can come of
(AI_SHORTCUTS), which the pinned builds, compared with the original, do not contain. Here the release's C is linked
twice, as it ships and with -DFMP_AI_EXHAUSTIVE (every search made, as the pinned builds), and both run on the 68000
emulator over the same boards (ai_plans_target.c: the game's two saved problems, reshuffled by a seed). After each planner the
two must agree on its answer, its plan and its best score, and on the board it borrows for its trial moves.

`python3 atari/release/test_ai_plans.py` (the venv's) prints each planner's 68000 cycles in both, over the same boards.
The boards come from bin/ (not committed): without it the test is skipped."""
import statistics
import struct
import sys
import tempfile
from collections import Counter
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "splice"), str(HERE.parents[2] / "tools")]
import splice                                    # noqa: E402
import release                                   # noqa: E402
import pak                                       # noqa: E402  (projects/fmp/tools/pak.py)
from recreate_kit import project                 # noqa: E402
project.load(splice.RECREATE)
from recreate_kit.oracle import emu              # noqa: E402

BIN = splice.RECREATE.parent / "bin"
SAVED_GAMES, MAPS_PAK = [BIN / "PROBLEM1.FUL", BIN / "PROBLEM2.FUL"], BIN / "MAREE.PAK"
EXHAUSTIVE_FLAG = "-DFMP_AI_EXHAUSTIVE"
SETUP = "bench_board"
PLANNERS = ("ai_plan_astronef_capture", "ai_try_capture", "ai_try_attack", "bench_choose_move")   # ai_fight's order
RAM_BYTES, ARENA, STACK_TOP, SENTINEL = 0x100000, 0x80000, 0xff000, 0x2     # the program is linked at 0x10000
GAME_AT, MAPS_AT, BENCH_AT = 0x70000, 0x72000, 0x7f000
TIDE_MAPS, BOARD_HEXES = 3, 37 * 24
PLAN_AT, PLAN_BYTES = BENCH_AT + 6 * 4, 30       # struct bench: the arena, the game, three maps, the seed, the plan
BOARD_POINTERS = {"unit_table": 0x640, "unit_map": BOARD_HEXES, "hex_flags": 2 * BOARD_HEXES}
PLANS, SCORES = ("capture_plan", "shot_plan"), ("capture_best_score", "shot_best_score")
BOARDS, SHARDS = 240, 12
pytestmark = pytest.mark.skipif(not all(path.exists() for path in (*SAVED_GAMES, MAPS_PAK)), reason="the game's bin/ files are not here")


class Program:
    """one build of the release, its image and symbols"""

    def __init__(self, build, defines=()):
        elf = release.compile_and_link(build, defines=defines, extra=(HERE / "ai_plans_target.c",), roots=(SETUP, *PLANNERS))
        self.base, self.blob, _, self.symbols = splice.read_elf(elf, release.SECTION)
        assert self.base + len(self.blob) < GAME_AT

    def board(self, seed):
        """the RAM after bench_board(seed)"""
        ram = bytearray(RAM_BYTES)
        ram[self.base:self.base + len(self.blob)] = self.blob
        game = SAVED_GAMES[seed % len(SAVED_GAMES)].read_bytes()
        ram[GAME_AT:GAME_AT + len(game)] = game
        maps = pak.split_entries(pak.decompress(MAPS_PAK.read_bytes()))[:TIDE_MAPS]
        for n, tide_map in enumerate(maps):
            ram[MAPS_AT + n * BOARD_HEXES:MAPS_AT + (n + 1) * BOARD_HEXES] = tide_map[:BOARD_HEXES]
        struct.pack_into(">6I", ram, BENCH_AT, ARENA, GAME_AT, *(MAPS_AT + n * BOARD_HEXES for n in range(TIDE_MAPS)), seed * 2654435761 % 2**32 | 1)
        self.call(ram, SETUP)
        return ram

    def call(self, ram, name):
        run = emu.run_bench(ram, self.symbols[name], BENCH_AT, STACK_TOP, SENTINEL, max_insns=400_000_000)
        return run["d0"] & 0xffff, run["cycles"]

    def observed(self, ram):
        """what a planner may leave behind: its plan, the best scores, and the board its trial moves borrow"""
        def at(address, length):
            return bytes(ram[address:address + length])

        def pointed(name):
            return struct.unpack_from(">I", ram, self.symbols[name])[0]
        seen = {"plan": at(PLAN_AT, PLAN_BYTES)}
        seen.update({name: at(self.symbols[name], PLAN_BYTES) for name in PLANS})
        seen.update({name: at(self.symbols[name], 2) for name in SCORES})
        seen.update({name: at(pointed(name), length) for name, length in BOARD_POINTERS.items()})
        return seen


@pytest.fixture(scope="module")
def programs(tmp_path_factory):
    build = tmp_path_factory.mktemp("ai_plans")
    return Program(build / "shipped"), Program(build / "exhaustive", (EXHAUSTIVE_FLAG,))


def compare(programs, seeds):
    """every planner in turn on each seed's board in both programs: how often each found a plan, its cycles in both"""
    found, cycles = Counter(), {name: ([], []) for name in PLANNERS}
    for seed in seeds:
        rams = [program.board(seed) for program in programs]
        for name in PLANNERS:
            runs = [program.call(ram, name) for program, ram in zip(programs, rams)]
            assert runs[0][0] == runs[1][0], f"board {seed}: {name} answers {runs[0][0]}, the exhaustive one {runs[1][0]}"
            seen = [program.observed(ram) for program, ram in zip(programs, rams)]
            assert [what for what in seen[0] if seen[0][what] != seen[1][what]] == [], f"board {seed}: after {name}"
            found[name] += runs[0][0] != 0
            for taken, (_, count) in zip(cycles[name], runs):
                taken.append(count)
    return found, cycles


@pytest.mark.parametrize("shard", range(SHARDS))
def test_the_shortcuts_change_no_plan(programs, shard):
    seeds = range(shard, BOARDS, SHARDS)
    found, cycles = compare(programs, seeds)
    assert all(found[name] for name in PLANNERS[1:]), f"boards with nothing to plan: {dict(found)}"
    for name in PLANNERS[1:3]:
        shipped, exhaustive = map(sum, cycles[name])
        assert shipped < exhaustive, f"{name}: the shortcuts save nothing ({shipped} cycles, {exhaustive})"


def test_the_boards_hold_astronefs_to_capture(programs):
    """rare (a board in twelve), so counted over all the boards, with the shipped planner alone"""
    shipped = programs[0]
    assert sum(shipped.call(shipped.board(seed), PLANNERS[0])[0] != 0 for seed in range(BOARDS)) >= 10


def main():
    boards = int(sys.argv[1]) if len(sys.argv) > 1 else 40
    with tempfile.TemporaryDirectory() as build:
        programs = Program(Path(build) / "shipped"), Program(Path(build) / "exhaustive", (EXHAUSTIVE_FLAG,))
        found, cycles = compare(programs, range(boards))
    for name in PLANNERS:
        shipped, exhaustive = cycles[name]
        print(f"{name:26} plans on {found[name]:3} of {boards}; cycles, shipped / exhaustive: median "
              f"{int(statistics.median(shipped)):>11,} / {int(statistics.median(exhaustive)):>11,}, worst {max(shipped):>11,} / {max(exhaustive):>11,}")


if __name__ == "__main__":
    main()
