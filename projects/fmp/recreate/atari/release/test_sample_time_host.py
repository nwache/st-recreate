"""The release build's sample timing on the host (atari/release/host/sample_time_host.c says how it runs).

src/sound.c's sample_clocks_left is what the tide's dissolve paces on (board_view.c): the sample's time left, in MFP
clocks. It is checked here against a model of the Timer A interrupt itself, tick by tick (sample_step's read and
compare, then sample_once_end or sample_repeat_end at the tick past the end), not against the formula it uses; and
timer_a_hz, now timer_a_period's quotient, against the formula it had (the STE's DMA sound resamples at it).
Built with the host's gcc from sound.c's three functions, cut out by their first lines, against a copy of include/
without world_state.h's 68000 struct-layout assert (as test_map_buffer_host.py). No host gcc: skipped.
"""
import shutil
import subprocess
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parent.parent
KIT_INCLUDE = RECREATE.parent.parent.parent / "tools" / "recreate_kit" / "include"
LAYOUT_ASSERT = "_Static_assert(sizeof(struct ai_plan) == 30"
FIRST, LAST = "uint32_t timer_a_period(uint16_t rate)", "uint32_t sample_clocks_left(void)"
RELEASE_ONLY = "#ifndef FMP_PINNED\n"            # sample_clocks_left's guard, between the cut's first and last

MFP_CLOCK_HZ = 2457600
SLOW_RATE, SLOW_SHIFT = 0xFF, 2                  # include/sound.h's TIMER_A_SLOW_RATE / _SHIFT: from here /16
SAMPLE_LOOPING = 0xFF
WORD = 0xFFFF
# (mode, repeats, rate, pitch step, length, read pointer's offset): the tide's two sounds (sfx_09, sfx_09_b: entry 9,
# 0x16BC bytes, five passes), each from its start and from its third pass's middle, a one-pass sample, a bend that
# crosses into the /16 range, a pointer at the end's tick and a pointer past it
CASES = [(1, 5, 0xFA, -20, 0x16BC, 0), (1, 5, 0x96, 20, 0x16BC, 0), (1, 3, 0xD2, -20, 0x16BC, 0x0B5E),
         (1, 3, 0xAA, 20, 0x16BC, 0x0B5E), (0, 0, 0x9C, 0, 0xE06, 0), (0, 0, 0x9C, 0, 0xE06, 0x700),
         (1, 4, 0xF0, 8, 300, 0), (1, 2, 0x9C, 0, 300, 300), (0, 0, 0x9C, 0, 300, 301), (1, 1, 0x9C, 0, 300, 17)]


def period(rate):
    """set_timer_a_rate's Timer A: the data byte under its prescaler, in MFP clocks a tick"""
    word = rate - 0x10000 if rate & 0x8000 else rate
    slow = word >= SLOW_RATE
    data = ((rate << SLOW_SHIFT) if slow else rate) & 0xFF
    return (16 if slow else 4) * (data or 256)


def old_timer_a_hz(rate):
    word = rate - 0x10000 if rate & 0x8000 else rate
    slow = word >= SLOW_RATE
    data = ((rate << SLOW_SHIFT) if slow else rate) & 0xFF
    return MFP_CLOCK_HZ // (16 if slow else 4) // (data or 256)


def interrupt_model(mode, repeats, rate, step, length, at):
    """the clocks until the interrupt finishes the sample: each tick at the rate Timer A then has; a byte while the
    pointer past it is not beyond the end, else the end -- one pass fewer (finished at none, or at once in mode 0),
    the rate bent, the pointer back at the start"""
    clocks = 0
    while True:
        clocks += period(rate)
        at += 1
        if at <= length:
            continue
        if not mode:
            return clocks
        repeats -= 1
        if not repeats:
            return clocks
        rate = (rate + step) & WORD
        at = 0


@pytest.fixture(scope="module")
def host(tmp_path_factory):
    if shutil.which("gcc") is None:
        pytest.skip("no host gcc")
    work = tmp_path_factory.mktemp("sample_time")
    include = work / "include"
    shutil.copytree(RECREATE / "include", include)
    world_state = include / "world_state.h"
    text = world_state.read_text()
    assert text.count(LAYOUT_ASSERT) == 1, "world_state.h's layout assert moved: update LAYOUT_ASSERT"
    world_state.write_text("\n".join(line for line in text.splitlines() if LAYOUT_ASSERT not in line) + "\n")
    source = (RECREATE / "src" / "sound.c").read_text()
    start, last = source.index(FIRST), source.index(LAST)
    part = work / "sound_part.c"
    functions = source[start:source.index("\n}\n", last) + 3].replace(RELEASE_ONLY, "")   # (its #endif left behind)
    part.write_text('#include "sound.h"\n' + functions)
    program = work / "sample_time_host"
    subprocess.run(["gcc", "-std=gnu99", "-O2", "-Wall", "-Wextra", "-Werror", f"-I{include}", f"-I{KIT_INCLUDE}",
                    "-o", program, HERE / "host" / "sample_time_host.c", part], check=True)

    def run(lines):
        out = subprocess.run([program], input="\n".join(lines) + "\n", capture_output=True, text=True, check=True)
        return [int(value) for value in out.stdout.split()]
    return run


def test_timer_a_hz_keeps_its_value_for_every_rate_word(host):
    rates = range(0x10000)
    assert host([f"hz {rate}" for rate in rates]) == [old_timer_a_hz(rate) for rate in rates]


def test_the_time_left_is_the_interrupts_own(host):
    lines = [f"left 1 0 {mode} {repeats} {rate} {step} {length} {at}" for mode, repeats, rate, step, length, at in CASES]
    expected = [0 if case[5] > case[4] else interrupt_model(*case) for case in CASES]   # (a one-pass pointer past the end)
    assert host(lines) == expected


def test_no_time_left_when_none_can_be_told(host):
    # nothing playing; the music playing (its steps); a sample looping until stopped
    assert host(["left 0 0 1 5 250 -20 5820 0", "left 1 1 1 5 250 -20 5820 0", f"left 1 0 1 {SAMPLE_LOOPING} 156 0 900 0"]) \
        == [0, 0, 0]
