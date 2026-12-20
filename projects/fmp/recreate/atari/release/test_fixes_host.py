"""The release's fixes of the original that no Hatari script reaches easily, checked on the host (README "Fixes of the
original"): each fixed function is cut out of its source and compiled with the host's gcc against a harness in
atari/release/host/ that hands it the input the original goes wrong on -- once as the release (the fix in), once with
-DFMP_PINNED (the original's behaviour, which the pinned builds keep for the differential). The release must give the
right answer and the pinned build the original's wrong one: that is the proof the test sees the bug at all.

As test_map_buffer_host.py: include/ is copied without world_state.h's 68000 struct-layout assert (a 64-bit host lays
struct ai_plan out wider). Without a host gcc the tests are skipped.
"""
import shutil
import subprocess
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parent.parent
KIT_INCLUDE = RECREATE.parents[2] / "tools" / "recreate_kit" / "include"
LAYOUT_ASSERT = "_Static_assert(sizeof(struct ai_plan) == 30"

pytestmark = pytest.mark.skipif(shutil.which("gcc") is None, reason="no host gcc")


def cut(source, signature):
    """the function whose definition starts at `signature`, up to its closing brace at the start of a line"""
    text = (RECREATE / "src" / source).read_text()
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 3]


def build_and_run(tmp_path, harness, parts, pinned):
    """the harness linked with the cut-out `parts` (a list of C texts), built as the release or as the pinned build;
    its standard output"""
    variant = tmp_path / ("pinned" if pinned else "release")
    include = variant / "include"
    shutil.copytree(RECREATE / "include", include)
    world_state = include / "world_state.h"
    text = world_state.read_text()
    assert text.count(LAYOUT_ASSERT) == 1, "world_state.h's layout assert moved: update LAYOUT_ASSERT"
    world_state.write_text("\n".join(line for line in text.splitlines() if LAYOUT_ASSERT not in line) + "\n")
    (variant / "parts.c").write_text("\n".join(['#include <stdint.h>', '#include "machine.h"', '#include "fmp_at.h"',
                                                '#include "misc.h"', '#include "tos.h"', *parts]))
    program = variant / "host"
    flags = ["-DFMP_PINNED"] if pinned else []
    subprocess.run(["gcc", "-std=gnu99", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", *flags,
                    f"-I{include}", f"-I{KIT_INCLUDE}", "-o", program, HERE / "host" / harness, variant / "parts.c"],
                   check=True)
    run = subprocess.run([program], capture_output=True, text=True, timeout=60)
    assert run.returncode == 0, run.stdout + run.stderr
    return run.stdout


def test_load_file_sizes_a_file_of_32_kb_or_more_whole(tmp_path):
    """bug 6: load_file took Fseek's size as a sign-extended word -- a 40,000-byte file read as -25,536 bytes"""
    parts = [cut("platform.c", "uint8_t *load_file(const char *name, uint8_t *buffer)")]
    assert build_and_run(tmp_path, "load_file_host.c", parts, pinned=False) == "read 40000\nmalloc 40000\n"
    wrong = 40000 - 0x10000 & 0xffffffff                 # the word's sign extension, as the Fread count
    assert build_and_run(tmp_path, "load_file_host.c", parts, pinned=True) == f"read {wrong}\nmalloc {wrong}\n"
