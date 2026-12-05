"""Pins split_decomp.py on a synthetic export: range assignment, prototypes, cross-module includes."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import split_decomp  # noqa: E402

SEP = split_decomp.SEPARATOR
DECOMP = f"""// Decompiled export of TEST.PRG
// 3 functions

{SEP}
// _start @ 00010000

void _start(void)

{{
  main();
}}

{SEP}
// main @ 00010010

/* plate comment
   over two lines */

int main(short argc,
        char **argv)

{{
  draw_box(1);
  return 0;
}}

{SEP}
// draw_box @ 00010100

void draw_box(short n)

{{
  return;
}}

"""


def test_split(tmp_path):
    (tmp_path / "decomp.c").write_text(DECOMP)
    (tmp_path / "modules.txt").write_text("# start module desc\n0x10010 game  top level\n    Runs the turns.\n\n    # a '#' in a note stays\n0x10100 gfx\n")
    (tmp_path / "names.txt").write_text("var 0x30000 frame_count  # ctx\nfn 0x10100 draw_box\n")
    out = tmp_path / "out"
    counts = split_decomp.split(tmp_path / "decomp.c", tmp_path / "modules.txt", out, tmp_path / "names.txt")

    assert counts == {"unassigned": 1, "game": 1, "gfx": 1}
    game_h = (out / "game.h").read_text()
    assert "int main(short argc, char **argv);  /* 0x10010 */" in game_h
    assert "/* game — top level */" in game_h
    game_c = (out / "game.c").read_text()
    assert '#include "gfx.h"' in game_c and "draw_box(1);" in game_c
    assert "/*\n * Runs the turns.\n * # a '#' in a note stays\n */" in game_c
    assert "Runs the turns" not in (out / "gfx.c").read_text()
    assert '#include "game.h"' in (out / "unassigned.c").read_text()
    assert "/* gfx */" in (out / "gfx.h").read_text()
    assert "extern undefined4 frame_count;  /* 0x30000 */" in (out / "globals.h").read_text()


def test_rerun_drops_stale_modules(tmp_path):
    (tmp_path / "decomp.c").write_text(DECOMP)
    (tmp_path / "modules.txt").write_text("0x10000 a\n")
    out = tmp_path / "out"
    (out).mkdir()
    (out / "old.c").write_text("stale")
    split_decomp.split(tmp_path / "decomp.c", tmp_path / "modules.txt", out)
    assert not (out / "old.c").exists() and (out / "a.c").exists()
