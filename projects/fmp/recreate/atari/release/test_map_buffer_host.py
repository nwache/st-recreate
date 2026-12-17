"""The terrain buffer's portable C, on the host (atari/release/host/map_buffer_host.c says what it checks).

The release build is the 68000's alone, so src/map_buffer.c's `#else` twins of its asm loops (the planned Linux/BSD
build's) are compiled nowhere else. Built here with the host's gcc: map_buffer.c whole, and from src/gfx.c only the
mask tables and draw_tile32_rows (gfx.c as a whole needs the target), against a copy of include/ without
world_state.h's 68000 struct-layout assert (a 64-bit host lays struct ai_plan out wider). The game's tiles and maps come
from bin/ (not committed): without them, or without a host gcc, the test is skipped.
"""
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parent.parent
PROJECT = RECREATE.parent
KIT_INCLUDE = PROJECT.parent.parent / "tools" / "recreate_kit" / "include"
sys.path.insert(0, str(PROJECT / "tools"))
import pak                                       # noqa: E402  (projects/fmp/tools/pak.py)

TILES_PAK, MAPS_PAK = PROJECT / "bin" / "TOUTSPR.PAK", PROJECT / "bin" / "MAREE.PAK"
TIDE_MAPS = 3                                    # normal, low, high: MAREE.PAK's first entries
BOARD_HEXES = 37 * 24
LAYOUT_ASSERT = "_Static_assert(sizeof(struct ai_plan) == 30"
GFX_MASKS = ("FMP_AT(0x1623c)", "FMP_AT(0x1633c)")   # the first and last mask table
GFX_ROWS = "void draw_tile32_rows("


def gfx_part():
    """gfx.c's mask tables and draw_tile32_rows, cut out of the file by their first lines."""
    source = (RECREATE / "src" / "gfx.c").read_text()
    masks = source[source.index(GFX_MASKS[0]):source.index("};", source.index(GFX_MASKS[1])) + 2]
    start = source.index(GFX_ROWS)
    rows = source[start:source.index("\n}\n", start) + 3]
    return "\n".join(['#include <stdint.h>', '#include "machine.h"', '#include "gfx.h"', "#define FMP_AT(address)",
                      masks, rows])


@pytest.mark.skipif(not (TILES_PAK.exists() and MAPS_PAK.exists()), reason="the game's bin/ PAK files are not here")
@pytest.mark.skipif(shutil.which("gcc") is None, reason="no host gcc")
def test_the_portable_terrain_buffer_draws_the_full_redraw(tmp_path):
    include = tmp_path / "include"
    shutil.copytree(RECREATE / "include", include)
    world_state = include / "world_state.h"
    text = world_state.read_text()
    assert text.count(LAYOUT_ASSERT) == 1, "world_state.h's layout assert moved: update LAYOUT_ASSERT"
    world_state.write_text("\n".join(line for line in text.splitlines() if LAYOUT_ASSERT not in line) + "\n")
    (tmp_path / "gfx_part.c").write_text(gfx_part())
    tiles = pak.split_entries(pak.decompress(TILES_PAK.read_bytes()))[0]
    maps = pak.split_entries(pak.decompress(MAPS_PAK.read_bytes()))[:TIDE_MAPS]
    (tmp_path / "tiles.bin").write_bytes(tiles)
    (tmp_path / "maps.bin").write_bytes(b"".join(board[:BOARD_HEXES] for board in maps))
    program = tmp_path / "map_buffer_host"
    subprocess.run(["gcc", "-std=gnu99", "-O2", "-Wall", "-Wextra", "-Werror", f"-I{include}", f"-I{KIT_INCLUDE}",
                    "-o", program, HERE / "host" / "map_buffer_host.c", tmp_path / "gfx_part.c",
                    RECREATE / "src" / "map_buffer.c"], check=True)
    run = subprocess.run([program, tmp_path / "tiles.bin", tmp_path / "maps.bin"], capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert run.stdout.startswith(f"{TIDE_MAPS * 2 * 400} views, 0 bytes differ"), run.stdout
