"""The emblem editor's reconstructed functions (EMBLEMES.TOS): where each is, how the original calls it, where its C
lives. The same table as ../catalog.py's for FULL.PRG, read the same ways: atari/splice/splice.py builds the spliced
EMBLEMES.TOS from it when FMP_SPLICE_TARGET=emblemes (atari/splice/target.py puts this directory first on the path),
and atari/splice/test_splice.py runs each row's cases (test/gen_*.py here) on it and on the original.

The C is in ../src/ beside the game's; the library routines the editor shares with FULL.PRG are the game's C, spliced
along (STATUS.md, "The emblem editor in FULL.PRG": step 1 found them the same routines).
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "tools"))
from recreate_kit.batch.schema import ARG_BYTES, RESULT_MASK, VARARGS, Function  # noqa: E402,F401  (re-exported)


FUNCTIONS = (
    # undo
    Function("save_undo", 0x10906, (), "emblem.c", native=True),
    Function("restore_undo", 0x10924, (), "emblem.c", native=True),
    # the zoomed grid
    Function("draw_grid_cell", 0x10942, ("w", "w", "w"), "emblem.c", native=True),
    Function("draw_zoom_grid", 0x1089c, ("w", "w"), "emblem.c", native=True),
    # the emblem's pixels
    Function("set_emblem_pixel", 0x109d2, ("l", "w", "w", "w"), "emblem.c", native=True),
    Function("get_emblem_pixel", 0x10a6c, ("l", "w", "w"), "emblem.c", result="w", native=True),
    Function("plot_emblem_pixel", 0x10970, ("w", "w", "w"), "emblem.c", native=True),
    Function("fill_emblem_span", 0x10cdc, ("l", "w", "w", "w", "w"), "emblem.c", native=True),
    Function("fill_emblem", 0x10858, ("w",), "emblem.c", native=True),
    # the fill tool
    Function("flood_fill", 0x10ae6, ("l", "w", "w", "w", "w", "w", "w", "w"), "emblem.c", native=True),
    Function("flood_fill_emblem", 0x10998, ("w", "w", "w"), "emblem.c", native=True),
    # the screens and the disk prompts (the editor's own: FULL.PRG's prompt routines of the same names differ)
    Function("save_editor_screen", 0x10ed4, (), "emblem.c", native=True),
    Function("restore_editor_screen", 0x10eec, (), "emblem.c", native=True),
    Function("prompt_insert_disk", 0x1136a, ("l", "w"), "emblem.c", symbol="editor_prompt_insert_disk", native=True),
    Function("prompt_game_disk", 0x1150a, (), "emblem.c", symbol="editor_prompt_game_disk", native=True),
    Function("prompt_save_disk", 0x11340, (), "emblem.c", symbol="editor_prompt_save_disk", native=True),
    Function("quit_confirmed", 0x10fb4, (), "emblem.c", result="w", native=True),
    # the patched plot, the files
    Function("set_plot_colour", 0x14498, ("w",), "emblem.c", native=True),
    Function("plot_pixel_patched", 0x144b6, ("w", "w"), "emblem.c", native=True),
    Function("file_size", 0x14880, ("l",), "emblem.c", result="l", native=True),
    Function("load_whole_file", 0x11f42, ("l",), "emblem.c", result="l", native=True),
    Function("save_whole_file", 0x11262, ("l", "l", "l"), "emblem.c", result="l", native=True),
    # the *.EMB dialogs (over the game's file_selector)
    Function("load_emblem", 0x10d26, (), "emblem.c", result="w", native=True),
    Function("save_emblem", 0x10de6, (), "emblem.c", result="w", native=True),
    # the command loop
    Function("editor_loop", 0x1002a, (), "emblem.c", native=True),
)

BY_NAME = {f.name: f for f in FUNCTIONS}
