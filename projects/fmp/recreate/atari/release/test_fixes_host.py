"""The release's fixes of the original that no Hatari script reaches easily, checked on the host (README "Fixes of the
original"): each fixed function is cut out of its source and compiled with the host's gcc against a harness in
atari/release/host/ that hands it the input the original goes wrong on -- once as the release (the fix in), once with
-DFMP_PINNED (the original's behaviour, which the pinned builds keep for the differential). The release must give the
right answer and the pinned build the original's wrong one: that is the proof the test sees the bug at all.

As test_map_buffer_host.py: include/ is copied without world_state.h's 68000 struct-layout assert (a 64-bit host lays
struct ai_plan out wider). Without a host gcc the tests are skipped.
"""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parent.parent
KIT_INCLUDE = RECREATE.parents[2] / "tools" / "recreate_kit" / "include"
LAYOUT_ASSERT = "_Static_assert(sizeof(struct ai_plan) == 30"


def header_define(header, name):
    """a number #defined in include/`header`"""
    return int(re.search(rf"^#define {name}\s+(\d+)", (RECREATE / "include" / header).read_text(), re.M).group(1))


BOARD_COLS, BOARD_ROWS = header_define("fmp.h", "BOARD_COLS"), header_define("fmp.h", "BOARD_ROWS")
HEX_DIRECTIONS = header_define("world_state.h", "HEX_DIRECTIONS")

pytestmark = pytest.mark.skipif(shutil.which("gcc") is None, reason="no host gcc")


def cut(source, signature):
    """the function whose definition starts at `signature`, up to its closing brace at the start of a line"""
    text = (RECREATE / "src" / source).read_text()
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 3]


def cut_table(source, first_line):
    """a table's definition, from its first line to its closing `};`"""
    text = (RECREATE / "src" / source).read_text()
    start = text.index(first_line)
    return text[start:text.index("};\n", start) + 3]


def build_and_run(tmp_path, harness, parts, pinned, flags=(), args=(), includes=(), check=True):
    """the harness linked with the cut-out `parts` (a list of C texts, after `includes`), built as the release or as the
    pinned build with `flags`, run with `args`: its standard output (`check`: refused unless it exits 0), else the
    finished process"""
    variant = tmp_path / ("pinned" if pinned else "release")
    include = variant / "include"
    if not variant.exists():
        shutil.copytree(RECREATE / "include", include)
        world_state = include / "world_state.h"
        text = world_state.read_text()
        assert text.count(LAYOUT_ASSERT) == 1, "world_state.h's layout assert moved: update LAYOUT_ASSERT"
        world_state.write_text("\n".join(line for line in text.splitlines() if LAYOUT_ASSERT not in line) + "\n")
    (variant / "parts.c").write_text("\n".join(['#include <stdint.h>', '#include "machine.h"', '#include "fmp_at.h"',
                                                '#include "misc.h"', '#include "tos.h"', '#include "emblem.h"',
                                                *(f'#include "{name}"' for name in includes), *parts]))
    program = variant / "host"
    defines = ["-DFMP_PINNED"] if pinned else []
    subprocess.run(["gcc", "-std=gnu99", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", *defines, *flags,
                    f"-I{include}", f"-I{KIT_INCLUDE}", "-o", program, HERE / "host" / harness, variant / "parts.c"],
                   check=True)
    run = subprocess.run([program, *args], capture_output=True, text=True, timeout=60)
    if not check:
        return run
    assert run.returncode == 0, run.stdout + run.stderr
    return run.stdout


def test_load_file_sizes_a_file_of_32_kb_or_more_whole(tmp_path):
    """bug 6: load_file took Fseek's size as a sign-extended word -- a 40,000-byte file read as -25,536 bytes"""
    parts = [cut("platform.c", "uint8_t *load_file(const char *name, uint8_t *buffer)")]
    assert build_and_run(tmp_path, "load_file_host.c", parts, pinned=False) == "read 40000\nmalloc 40000\n"
    wrong = 40000 - 0x10000 & 0xffffffff                 # the word's sign extension, as the Fread count
    assert build_and_run(tmp_path, "load_file_host.c", parts, pinned=True) == f"read {wrong}\nmalloc {wrong}\n"


def test_load_file_fails_cleanly_when_gemdos_does(tmp_path):
    """bug D: load_file sized its Malloc and its read by a failed Fseek's negative answer, read the file over low
    memory when Malloc answered 0, and left the file open when the read failed. The release returns 0 with nothing
    read, no handle open and the block it Malloc'd freed; the pinned build does each of the three"""
    parts = [cut("platform.c", "uint8_t *load_file(const char *name, uint8_t *buffer)")]
    release = {mode: build_and_run(tmp_path, "load_file_host.c", parts, False, (), [mode]) for mode in ("seek", "malloc", "read")}
    assert release == {"seek": "seek: result 0, malloc -1, read -1 at -1, open handles 0, freed 0\n",
                       "malloc": "malloc: result 0, malloc 40000, read -1 at -1, open handles 0, freed 0\n",
                       "read": "read: result 0, malloc 40000, read 40000 at 1048576, open handles 0, freed 1\n"}, release
    pinned = {mode: build_and_run(tmp_path, "load_file_host.c", parts, True, (), [mode]) for mode in ("seek", "malloc", "read")}
    assert "read 4294967232 at 1048576" in pinned["seek"], pinned          # -64 as the read's count
    assert " at 0, " in pinned["malloc"], pinned                            # the file read over low memory
    assert pinned["read"].endswith("open handles 1, freed 0\n"), pinned    # the handle left open, the block kept


FLOOD_FILL_PARTS = ("static uint16_t *pixel_group(", "void set_emblem_pixel(", "uint16_t get_emblem_pixel(",
                    "void fill_emblem_span(", "static int push_seed(", "static int seed_row(", "void flood_fill(",
                    "void flood_fill_emblem(")


def test_the_emblem_fill_stays_in_the_grid_and_fills_every_region_whole(tmp_path):
    """bug 9: the original's fill reached one column and one row past the 21 x 25 grid; bug 10: its 50-seed list
    overflowed into its count on a busy pattern, skipping or repeating seeds. The release fills a blank emblem inside
    the grid only, and every random pattern's region exactly as a breadth-first fill does; the pinned build does
    neither"""
    parts = [cut_table("emblem.c", "EMB_AT(0x14d30) const uint16_t pixel_bit_masks")] + \
        [cut("emblem.c", signature) for signature in FLOOD_FILL_PARTS]
    release = build_and_run(tmp_path, "flood_fill_host.c", parts, pinned=False).split("\n")
    assert release[0] == "outside 0", release
    assert release[1].startswith("wrong 0 of "), release
    pinned = build_and_run(tmp_path, "flood_fill_host.c", parts, pinned=True).split("\n")
    assert pinned[0] != "outside 0", pinned
    assert not pinned[1].startswith("wrong 0 of "), pinned


def ai_astronef_parts():
    """ai_return_to_astronefs with the frame sizes and the pair width it uses, cut out of ai_tactics.c"""
    text = (RECREATE / "src" / "ai_tactics.c").read_text()
    sizes = text[text.index("#ifdef FMP_PINNED\n#define ASTRONEF_HEXES_BYTES"):]
    sizes = sizes[:sizes.index("#endif\n") + 7]
    pair = next(line for line in text.splitlines() if line.startswith("#define HEX_PAIR_WORDS"))
    return [pair, sizes, cut("ai_tactics.c", "void ai_return_to_astronefs(int16_t mode)")]


STACK_GUARD = ("-fstack-protector-all",)        # a write past a frame's arrays aborts at its return
AI_INCLUDES = ("world_state.h", "players.h", "hex.h", "ai_script.h")


def test_the_astronef_rings_fit_four_astronefs_and_start_empty(tmp_path):
    """bug 7: ai_return_to_astronefs' 48-entry hex list held three astronefs' rings (15 hexes each): a player owning
    all four overran the frame. bug 17: with no astronef listed, it tested a word nothing wrote. The release lists
    60 hexes for four and builds nothing for none; the pinned build overruns (the stack protector stops it) and, the stack
    painted, takes the unwritten word for a list"""
    parts = ai_astronef_parts()
    four = build_and_run(tmp_path, "astronef_ring_host.c", parts, False, STACK_GUARD, ["4"], AI_INCLUDES)
    assert four == "owned 4: hexes 60, graphs 1\n", four
    none = build_and_run(tmp_path, "astronef_ring_host.c", parts, False, STACK_GUARD, ["0"], AI_INCLUDES)
    assert none == "owned 0: hexes -1, graphs 0\n", none
    overrun = build_and_run(tmp_path, "astronef_ring_host.c", parts, True, STACK_GUARD, ["4"], AI_INCLUDES, check=False)
    assert overrun.returncode != 0, overrun.stdout + overrun.stderr[:400]   # the stack protector's abort
    unwritten = build_and_run(tmp_path, "astronef_ring_host.c", parts, True, (), ["0"], AI_INCLUDES)
    assert unwritten.startswith("owned 0: hexes ") and unwritten.endswith(", graphs 1\n"), unwritten   # a list built


def pen_number_parts():
    """pen_number and what it needs, cut out of text.c, and a wrapper the harness can call (pen_number is static)"""
    return [cut_table("text.c", "struct pen {"), "void pen_string(struct pen *pen, const char *text);",
            cut("text.c", "uint32_t emit_decimal_digit("), cut("text.c", "static void pen_number("),
            "void call_pen_number(uint32_t value, uint32_t power)\n{\n    struct pen pen = {0, 0, 0, 0};\n"
            "    pen_number(&pen, value, power);\n}\n"]


def test_a_number_too_wide_for_its_digits_shows_the_largest_and_writes_nothing_before(tmp_path):
    """bug 8: pen_number drew the characters after '9' for a value too wide for its digits, and a first digit that
    wrapped to NUL (20800 in three digits: 208) wrote a '0' into the byte before digit_buffer. The release shows the
    field's largest and leaves that byte alone; the pinned build writes it"""
    link = ("-Wl,--defsym=digit_buffer=area+1",)         # digit_buffer one byte into the harness's watched area
    release = build_and_run(tmp_path, "pen_number_host.c", pen_number_parts(), False, link, (), ("text.h",))
    assert release == ("42/100: [ 42] before #\n0/100: [  0] before #\n1234/100: [999] before #\n"
                       "20800/100: [999] before #\n65535/10000: [65535] before #\n"
                       "4000000000/100000: [999999] before #\n"), release
    pinned = build_and_run(tmp_path, "pen_number_host.c", pen_number_parts(), True, link, (), ("text.h",))
    assert "20800/100: [] before 0\n" in pinned, pinned
    assert "1234/100: [<34] before #\n" in pinned, pinned


def test_a_refused_boarding_ends_the_loop(tmp_path):
    """bug 16: in ai_return_to_astronefs' mode 0 a load the astronef refuses spends nothing, the unit stays beside it
    at cost 0 and is chosen again, for ever. The release stops after the round that spent nothing; the pinned build
    goes round until the harness's cap"""
    parts = ai_astronef_parts()
    release = build_and_run(tmp_path, "astronef_ring_host.c", parts, False, (), ["r"], AI_INCLUDES)
    assert release.endswith("refused: rounds 1\n"), release
    pinned = build_and_run(tmp_path, "astronef_ring_host.c", parts, True, (), ["r"], AI_INCLUDES)
    assert "(for ever)" in pinned, pinned


def test_a_released_arrow_key_does_not_swallow_the_next_byte(tmp_path):
    """bug 18: ikbd_read_byte tested the overrun bit in a status a scancode had replaced -- an arrow key's release
    leaves its bit's complement, bit 5 set -- and read the data port again, losing the next byte. The release takes
    the A key pressed after an arrow's press and release; the pinned build loses it"""
    parts = [cut("ikbd.c", "static inline volatile uint8_t *high_byte("),
             "static uint8_t dispatch_packet(uint8_t status) { return status; }   /* no packet in these bytes */",
             cut("ikbd.c", "static uint8_t scancode(uint8_t code)"), cut("ikbd.c", "void ikbd_read_byte(void)")]
    release = build_and_run(tmp_path, "ikbd_byte_host.c", parts, False, (), (), ("hw.h", "ikbd.h"))
    assert release == "up, up released, A: data reads 3, last_key 30, arrows 0\n", release
    pinned = build_and_run(tmp_path, "ikbd_byte_host.c", parts, True, (), (), ("hw.h", "ikbd.h"))
    assert pinned == "up, up released, A: data reads 3, last_key 0, arrows 0\n", pinned


OVERVIEW_INCLUDES = ("stddef.h", "gfx.h", "menu.h", "players.h", "panels.h", "text.h", "screen.h", "cursor.h", "ikbd.h", "board_view.h",
                     "sched.h", "regs.h")


def overview_parts():
    """overview_screen with its key table, its file's static helpers stubbed: the kinds and tide shown, a choice, a
    preview -- none reached -- and the release wait, counted"""
    return ["extern int release_waits;",
            "static void overview_kinds(void) {}",
            "static int overview_released(void) { release_waits++; return 1; }",
            "static void cycle_minimap_tide(void) {}",
            "static int16_t overview_choose(int16_t choice, int16_t x, int16_t y, int16_t redraw, int16_t *running)\n"
            "{ (void)choice, (void)x, (void)y, (void)running; return redraw; }",
            "static void overview_preview(int16_t choice) { (void)choice; }",
            cut_table("overview.c", "enum overview_choice {"),
            cut_table("overview.c", "static const struct { uint8_t key; uint8_t choice; } overview_keys[] = {"),
            cut("overview.c", "void overview_screen(void)")]


def test_the_overview_first_pass_does_not_take_d4_for_its_redraw_flag(tmp_path):
    """bug 19: overview_screen's first pass took whatever its caller left in d4 as its redraw flag: a second full draw
    and a release wait. The release draws once and waits for nothing; the pinned build, d4 nonzero, does both"""
    release = build_and_run(tmp_path, "overview_host.c", overview_parts(), False, (), (), OVERVIEW_INCLUDES)
    assert release == "draws 1, release waits 0\n", release
    pinned = build_and_run(tmp_path, "overview_host.c", overview_parts(), True, (), (), OVERVIEW_INCLUDES)
    assert pinned == "draws 2, release waits 1\n", pinned


def test_a_glyph_ignores_the_high_byte_and_crosses_the_top_clip_whole(tmp_path):
    """bug 20: draw_char's glyph index kept the character's high byte, and a row cut at the top clip moved the font on
    by the row's screen offset + 1. The release draws 0x0141 as 'A' and the rows of an 'A' crossing the clip as the
    glyph's own; the pinned build draws other bytes for both"""
    parts = [cut("text.c", "void draw_char(uint16_t ch, uint8_t *screen, const uint8_t *font, int16_t x, int16_t y)")]
    release = build_and_run(tmp_path, "draw_char_host.c", parts, False, (), (), ("gfx.h", "text.h"))
    assert release == "high byte: same\nclipped: 5 rows match\ntall clipped: 13 rows match\n", release
    pinned = build_and_run(tmp_path, "draw_char_host.c", parts, True, (), (), ("gfx.h", "text.h"))
    assert "high byte: differs\n" in pinned and "\nclipped: 5 rows match" not in pinned, pinned
    assert "tall clipped: 13 rows match" not in pinned, pinned


def test_an_emblem_file_is_kept_only_when_it_fits_and_is_an_emblem(tmp_path):
    """bugs 4, 5, A, B: the release's load_emblem_bank (no pinned twin: the original had none -- the Hatari runs of
    emblem_cancel.py and editor_check.py show the original going wrong) keeps the game's and the editor's emblems,
    29 to 31 rows (a 32-row one overran a set-up slot and lost its last row to the editor's name), holding the rows
    their header declares, and refuses the rest, the block left as it was"""
    parts = [cut("files.c", "static int emblem_bank_valid(const uint8_t *bank, int32_t length)"),
             cut("files.c", "int load_emblem_bank(const char *name, uint8_t *block, uint32_t room)")]
    out = build_and_run(tmp_path, "emblem_bank_host.c", parts, False, (), (), ("crt0.h",))
    as_it_was = "refused, block aa aa aa aa aa aa"
    assert out.splitlines() == [
        "FLAG001 (2 x 31): kept, block 00 00 00 04 02 1f", f"32 rows (no game file): {as_it_was}",
        "rows 29: kept, block 00 00 00 04 02 1d", f"rows 28: {as_it_was}", f"rows 33: {as_it_was}", f"3 groups: {as_it_was}",
        f"offset 8: {as_it_was}", "as long as the block: kept, block 00 00 00 04 02 1f", f"short for its rows: {as_it_was}",
        f"one byte longer: {as_it_was}", f"empty: {as_it_was}", f"missing: {as_it_was}", f"will not open: {as_it_was}"], out


def step_parts():
    """the on-board tests and the game's step table they and the scans read, cut out of their sources"""
    return [cut_table("world_state.c", "FMP_AT(0x29082) const int16_t hex_step_table"),
            cut("board_setup.c", "uint32_t hex_on_board(int16_t col, int16_t row)"),
            cut("hex.c", "uint32_t hex_step_on_board(int16_t col, int16_t row, int16_t dir)")]


def capture_parts():
    """the neighbour scans and the refresh, with what they read, cut out of their sources"""
    text = (RECREATE / "src" / "board_setup.c").read_text()
    skip = text[text.index("#ifdef FMP_PINNED\n#define SKIP_OFF_BOARD"):]
    skip = skip[:skip.index("#endif\n") + 7]
    return [*step_parts(),
            cut("board_setup.c", "static uint8_t *own_free_unit_on(int32_t hex, int16_t player)"),
            cut("board_setup.c", "static uint8_t *adjacent_combat_unit("),
            cut("board_setup.c", "static int step_if_on_board("), skip, "#define PAIR_LIST_MAX (2 * HEX_DIRECTIONS)",
            cut("board_setup.c", "int16_t count_adjacent_combat_units("),
            cut("board_setup.c", "int16_t count_combat_units_next_to_pair("),
            "static uint8_t unit_at(int16_t col, int16_t row) { return unit_map[board_index(col, row)]; }",
            cut("combat.c", "int16_t find_capturable_astronef(int16_t col, int16_t row)"),
            cut("ai_turn.c", "void orient_astronef(uint8_t *astronef)"),
            cut("game.c", "void update_others_stuck_flags(int16_t player)")]


def test_the_capture_scans_stay_on_the_board_and_count_each_unit_once(tmp_path):
    """bugs 13, E, 14, 15 (and F through the count): a capture needs two units -- the original counted one twice at the board's edge (an
    off-board direction re-tested the previous neighbour) and beside a barge (its duplicate test read listed[dir]);
    stepped off the board into another column's far edge (find_capturable_astronef, orient_astronef, which also took
    ore for a turret); and refreshed its own player's stuck flags for each other player. The release does none"""
    parts, includes = capture_parts(), ("world_state.h", "players.h", "hex.h")
    release = build_and_run(tmp_path, "capture_host.c", parts, False, (), (), includes)
    assert release == ("edge count 1\nbottom count 1\nbarge count 1\nedge barge count 1\nfar astronef 0\n"
                       "near astronef 13\norient edge 1, orient ore 1\nothers refreshed 1 3\n"), release
    pinned = build_and_run(tmp_path, "capture_host.c", parts, True, (), (), includes)
    assert pinned == ("edge count 2\nbottom count 0\nbarge count 2\nedge barge count 2\nfar astronef 13\n"
                      "near astronef 13\norient edge 0, orient ore 0\nothers refreshed 2 2\n"), pinned


def board_hex(col, row):
    """hex_on_board's rule, from its source: every column on the board; an odd column has no row 0 and no row 23"""
    odd = col & 1
    return 0 <= col < BOARD_COLS and odd <= row < BOARD_ROWS - odd


def step_answers(tmp_path, pinned):
    """{(col, row, dir): hex_step_on_board's answer} over the whole board, directions -1..6"""
    out = build_and_run(tmp_path, "step_host.c", step_parts(), pinned, (), (), ("world_state.h", "hex.h"))
    return {tuple(map(int, line.split()[:3])): int(line.split()[3]) for line in out.splitlines()}


def test_a_step_is_on_the_board_when_the_hex_it_lands_on_is(tmp_path):
    """bug F: the original's hex_step_on_board takes the parity the wrong way round at the bottom edge. The release
    answers whether the neighbour (the game's step table) is a hex of the board, for every hex and direction, and refuses
    a direction outside 0..5; the pinned build refuses the real hex straight below (even column, 22) and lets four kinds of
    step from the two bottom rows onto an odd column's half hex 23"""
    table = {}
    for name, values in re.findall(r"\[HEX_STEP_(\w+)\] = \{([^}]*)\}", step_parts()[0]):
        table[name] = [int(value) for value in values.split(",")]
    assert sorted(table) == ["COL", "ROW_EVEN", "ROW_ODD"], table

    def truth(col, row, dir):
        if not 0 <= dir < HEX_DIRECTIONS:
            return 0
        rows = table["ROW_ODD" if col & 1 else "ROW_EVEN"]
        return int(board_hex(col + table["COL"][dir], row + rows[dir]))

    release = step_answers(tmp_path, pinned=False)
    assert len(release) == BOARD_COLS * BOARD_ROWS * (HEX_DIRECTIONS + 2), len(release)
    assert {key for key, answer in release.items() if answer != truth(*key)} == set()
    pinned = step_answers(tmp_path, pinned=True)
    wrong = {key for key, answer in pinned.items() if board_hex(*key[:2]) and answer != truth(*key)}
    even, odd, bottom = range(0, BOARD_COLS, 2), range(1, BOARD_COLS, 2), BOARD_ROWS - 1
    assert wrong == ({(col, bottom - 1, 1) for col in even} | {(col, bottom - 1, 1) for col in odd}
                     | {(col, bottom - 1, 2) for col in even if col < BOARD_COLS - 1}
                     | {(col, bottom, 3) for col in even if col < BOARD_COLS - 1}
                     | {(col, bottom, 5) for col in even if col > 0}), sorted(wrong)


GAME_FILE_BYTES, EMBLEM_FILE_BYTES = 7410, 0x222        # a saved game (PROBLEM1.FUL's size), an emblem as the editor saves it
SAVE_NAME_SLOTS = 230                                   # list_save_files' area holds this many names


def game_file_part():
    """transfer_game_file with the parts and the two movers it uses, cut out of disk.c"""
    text = (RECREATE / "src" / "disk.c").read_text()
    parts = text[text.index("struct file_part {"):text.index("/* $1D510")]
    return [parts, cut("disk.c", "static int16_t open_game_file("), cut("disk.c", "static int32_t move_game_bytes("),
            cut("disk.c", "int32_t transfer_game_file("),
            "\n".join(["#ifndef FMP_PINNED", "extern uint8_t *pak_screen_buffer;", cut("disk.c", "static uint32_t game_file_bytes("),
                       cut("disk.c", "static int game_file_valid("), "int read_game_file(const char *name);",
                       cut("disk.c", "static int read_game_file(").replace("static ", "", 1),
                       cut("disk.c", "void restore_saved_game("), "const struct file_part *game_parts(void);",
                       "const struct file_part *game_parts(void)", "{", "    static struct file_part all[10];",
                       "    const struct file_part parts[] = GAME_FILE_PARTS;",
                       "    _Static_assert(sizeof all == sizeof parts, \"the game file's parts\");",
                       "    for (int i = 0; i < 10; i++)", "        all[i] = parts[i];", "    return all;", "}", "#endif"])]


def test_a_save_on_a_full_disk_is_an_error(tmp_path):
    """a full disk's Fwrite answers the bytes that fitted, no error: the original called the cut file saved (and a cut
    file loaded). The release fails, the file closed, and deleted when it was being saved"""
    parts = game_file_part() + [cut("emblem.c", "int32_t save_whole_file("), cut("files.c", "int16_t list_save_files(")]

    def run(pinned, *args):
        return build_and_run(tmp_path, "save_file_host.c", parts, pinned, ("-no-pie",), [str(arg) for arg in args],
                             ("world_state.h", "players.h", "crt0.h"))
    saved, cut_short, not_read = ("result 0, open handles 0, deleted 0\n", "result -1, open handles 0, deleted 1\n",
                                  "result -1, open handles 0, deleted 0\n")
    for what, size in (("game", GAME_FILE_BYTES), ("emblem", EMBLEM_FILE_BYTES)):
        assert run(False, what, size) == saved
        assert run(False, what, size - 1) == cut_short
        assert run(True, what, size - 1) == saved       # the original's: a truncated file, no error
    assert run(False, "load", GAME_FILE_BYTES) == saved
    assert run(False, "load", GAME_FILE_BYTES - 1) == not_read
    # the menu's load (read_game_file, restore_saved_game): a whole saved game, each part back in its place
    for size, players, turn, answer in ((GAME_FILE_BYTES, 4, 25, "read, parts right 10 of 10"), (GAME_FILE_BYTES, 1, 1, "read, parts right 10 of 10"),
                                        (GAME_FILE_BYTES - 1, 4, 25, "refused"), (0, 4, 25, "refused"), (GAME_FILE_BYTES, 0, 1, "refused"),
                                        (GAME_FILE_BYTES, 5, 1, "refused"), (GAME_FILE_BYTES, 2, 0, "refused"), (GAME_FILE_BYTES, 2, 26, "refused")):
        assert run(False, "choose", size, players, turn) == f"{answer}, open handles 0, blocks 0\n", (size, players, turn)
    # the selector's list: a hard disk's folder can hold more files than its area
    assert run(False, "list", 3) == "count 3, past the area 0\n"
    assert run(False, "list", 2 * SAVE_NAME_SLOTS) == f"count {SAVE_NAME_SLOTS - 1}, past the area 0\n"
    assert not run(True, "list", 2 * SAVE_NAME_SLOTS).endswith("past the area 0\n")


Y_AT_US, Y_AT_GERMAN, W_AT_FRENCH = 0x15, 0x2c, 0x11    # scancodes: a German Y is where a French W is


def test_the_quit_question_takes_the_keyboards_own_y(tmp_path):
    """yes_key: the key that types a y, whatever the layout, with the game's scancode swap undone"""
    parts = ["extern volatile uint8_t keyboard_remap;", "extern const uint8_t scancode_remap_table[];", "#define KEEP_ADDRESS 0xffffffffu",
             "int32_t host_keytbl(uint32_t plain, uint32_t shifted, uint32_t capslock);", "#define tos_keytbl host_keytbl",
             "int yes_key(uint8_t key);", cut("desktop.c", "static int yes_key(").replace("static ", "", 1)]

    def yes(y_at, remap, key):
        return build_and_run(tmp_path, "yes_key_host.c", parts, False, ("-no-pie",), [str(y_at), str(remap), str(key)]) == "yes\n"
    assert yes(Y_AT_US, 0, Y_AT_US) and yes(Y_AT_US, 1, Y_AT_US)
    assert not yes(Y_AT_US, 0, Y_AT_GERMAN)
    assert yes(Y_AT_GERMAN, 0, Y_AT_GERMAN)
    assert yes(Y_AT_GERMAN, 1, W_AT_FRENCH) and not yes(Y_AT_GERMAN, 1, Y_AT_GERMAN)   # swapped by the driver: undone


# a QWERTY keyboard's letters, each row's scancodes in a run, and the comma's key; the French one's by the same letters
QWERTY_ROWS = {0x10: "QWERTYUIOP", 0x1e: "ASDFGHJKL", 0x2c: "ZXCVBNM,"}
FRENCH_ROWS = {0x10: "AZERTYUIOP", 0x1e: "QSDFGHJKLM", 0x2c: "WXCVBN"}


def test_every_letter_is_its_own_key_on_both_keyboards(tmp_path):
    """bug M: on a QWERTY keyboard the original took the comma's key for M, and M for nothing"""
    parts = [cut_table("files.c", "FMP_AT(0x29d54) const uint8_t key_ascii["),
             "#ifdef FMP_PINNED" + cut_table("ikbd.c", "\n#define REMAP_RIGHT_OF_L 0x33"),
             cut("ikbd.c", "static uint8_t scancode(uint8_t code)"), "uint8_t press(uint8_t code) { return scancode(code); }"]

    def typed(pinned, remap, rows):
        codes = [first + n for first, letters in rows.items() for n in range(len(letters))]
        return build_and_run(tmp_path, "keyboard_host.c", parts, pinned, (), [str(remap), *map(str, codes)], ("ikbd.h", "text.h")).strip()
    qwerty, french = "".join(QWERTY_ROWS.values()), "".join(FRENCH_ROWS.values())
    assert typed(False, 1, QWERTY_ROWS) == qwerty.replace(",", ".")
    assert typed(False, 0, FRENCH_ROWS) == french
    assert typed(True, 1, QWERTY_ROWS) == qwerty.replace("M,", ".M")   # the original's


SYSTEM_DMA_SOUND, SYSTEM_BLITMODE = 1, 2         # src/ste.c, what read_system_sv answers
RING_BYTES, MASK_BYTES = 4096, (4096 + 1) * 2    # src/ste_sound.c; src/ste_blit.c, a word past the mask included


def test_the_starts_memory_is_handed_out_once(tmp_path):
    """start_memory: nothing before the menu is left; then even blocks, one after the other, to the last byte; Malloc for
    what does not fit, and the rest still there for a smaller one"""
    text = (RECREATE / "src" / "game.c").read_text()
    parts = [text[text.index("extern uint8_t fmp_start_only[]"):text.index("void start_memory_open(void)")],
             cut("game.c", "void start_memory_open("), cut("game.c", "uint8_t *start_memory("),
             "uint8_t *allocate(uint32_t bytes);", cut("game.c", "static uint8_t *allocate(").replace("static ", "", 1)]

    def ask(*sizes):
        return build_and_run(tmp_path, "start_memory_host.c", parts, False, ("-no-pie", '-DROOM_TEXT="100"', "-Wno-int-to-pointer-cast"),
                             [str(size) for size in sizes], ("start_memory.h",))
    assert ask(73, 20, 8, 6, 2) == " malloc 73 open 0 74 malloc 8 94 malloc 2 again 0\n"
    assert ask(100, 1) == " malloc 100 open 0 malloc 1 again 0\n"
    assert ask(101, 99) == " malloc 101 open malloc 101 0 again malloc 101\n"


def source_defines(source, *names):
    """the #define lines of `names` in src/`source`, without their comments"""
    text = (RECREATE / "src" / source).read_text()
    return "\n".join(re.search(rf"^#define {name}\b.*?(?=\s*/\*|$)", text, re.M).group(0) for name in names)


def test_the_ste_extras_take_only_memory_the_game_can_spare(tmp_path):
    """ste_detect: the DMA sound's ring and the blitter's mask are Malloc'd on the machines that have the hardware, when
    MEMORY_WANTED_KB stays free beside them; else the PSG plays and the 68000 draws the sprites, the mixer set all the
    same"""
    blit = (RECREATE / "src" / "ste_blit.c").read_text()
    sprite = blit[blit.index("static struct {\n    const uint8_t *src;\n    uint8_t *dst;\n    uint16_t groups, rows, skip"):]
    parts = ["int32_t read_system_sv(void);", "int32_t sprite_sv(void);", "static int8_t *ring;", "static uint16_t *mask;",
             sprite[:sprite.index("} sprite;") + 9],
             source_defines("ste.c", "XBIOS_BLITMODE", "BLITMODE_ASK", "BLITMODE_PRESENT", "SYSTEM_DMA_SOUND", "SYSTEM_BLITMODE",
                            "SYSTEM_STE_VIDEO"),
             source_defines("ste_blit.c", "SKEW_BITS", "ALL_BITS", "WORD_BYTES", "MASK_WORDS", "SPRITE_MIN_WORDS"),
             source_defines("ste_sound.c", "RING_BYTES"), cut("ste.c", "uint8_t *ste_buffer("), cut("ste_sound.c", "int ste_sound_alloc("),
             cut("ste_blit.c", "void ste_blit_alloc("), cut("ste_blit.c", "int ste_blit_sprite("), cut("ste.c", "void ste_detect(")]

    def detect(system, blitter, free):
        return build_and_run(tmp_path, "ste_detect_host.c", parts, False, ("-no-pie", "-DFMP_STE", "-Wno-pointer-to-int-cast"),
                             [str(system), str(blitter), str(free)], ("gfx.h", "desktop.h", "ste.h"))
    wanted = header_define("desktop.h", "MEMORY_WANTED_KB") * 1024
    ste, st = SYSTEM_DMA_SOUND | SYSTEM_BLITMODE, 0
    assert detect(ste, 1, wanted + RING_BYTES + MASK_BYTES) == \
        f"present 3 enabled 3 mixer 1 blocks {RING_BYTES} {MASK_BYTES} sprite by the blitter\n"
    assert detect(ste, 1, wanted + RING_BYTES + MASK_BYTES - 1) == f"present 3 enabled 3 mixer 1 blocks {RING_BYTES} sprite by the 68000\n"
    assert detect(ste, 1, wanted + RING_BYTES - 1) == "present 1 enabled 1 mixer 1 blocks sprite by the 68000\n"
    assert detect(SYSTEM_BLITMODE, 1, wanted + MASK_BYTES) == f"present 1 enabled 1 mixer 0 blocks {MASK_BYTES} sprite by the blitter\n"
    assert detect(st, 1, 2 * wanted) == "present 0 enabled 0 mixer 0 blocks sprite by the 68000\n"
    assert detect(SYSTEM_BLITMODE, 0, 2 * wanted) == "present 0 enabled 0 mixer 0 blocks sprite by the 68000\n"
