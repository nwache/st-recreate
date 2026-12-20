"""The target build's own tools, checked on themselves: the stub generator's register paths, splice.py's variant
build (what the kit's target mutants compile), and oracle_call's shifted loads (what the splice cases are drawn from).

test_splice.py runs them end to end, but a stub path no catalog row takes, a variant flag that silently compiled the
unmutated file, or a shifted load that answered about the Ghidra image would pass it unseen: the first is never
generated, the second turns every mutant into a survivor, the third only draws other scenes.
"""
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parents[1]
sys.path.insert(0, str(RECREATE / "test"))
sys.path.insert(0, str(RECREATE))
sys.path.insert(0, str(HERE))

import harness                       # noqa: E402,F401  (binds the kit to this project)
import oracle_call                   # noqa: E402
import splice                        # noqa: E402
from recreate_kit.batch.schema import Function   # noqa: E402

RANDOM_HIGH, RANDOM_LOW = 0x2a15a, 0x2a15c          # include/screen.h: random16's state
SHIFT = 0x4000                                      # test_splice.py's


def _stub(**row):
    return splice.stub_source([Function("probe", 0x10000, source="probe.c", **row)])


def test_a_word_is_widened_in_d1_when_d0_holds_an_argument():
    stub = _stub(args=("w", "w"), regs=("d0", "a0"))
    assert "move.w %a0,%d1" in stub and "move.w %d0,%d1" in stub
    assert "move.w %a0,%d0" not in stub                  # d0 is the argument, never the scratch


def test_an_out_register_is_loaded_after_the_call_and_left_out_of_the_restore():
    stub = _stub(args=("l",), regs=("d0",), outs=("d1", "d2"))
    lines = stub.splitlines()
    call = next(i for i, line in enumerate(lines) if "jsr" in line)
    assert "pea (%sp)" in stub and lines.index("\tpea (%sp)\t\t| ...the C's last argument") < call
    assert [line.split(",")[1].split()[0] for line in lines[call:] if "| out" in line] == ["%d1", "%d2"]
    assert all("%d1" not in line for line in lines if "movem.l" in line)   # restoring d1 would undo the out


def test_arguments_in_d0_and_d1_with_a_word_to_widen_are_refused():
    with pytest.raises(SystemExit, match="no scratch left"):
        _stub(args=("w", "l"), regs=("d0", "d1"))
    assert "jsr probe" in _stub(args=("l", "l"), regs=("d0", "d1"))   # longs need no scratch: lmul32's shape


def _variant(tmp_path, *options):
    return subprocess.run([sys.executable, str(HERE / "splice.py"), "--build", str(tmp_path / "build"), *options],
                          cwd=RECREATE, capture_output=True, text=True)


def test_a_replaced_source_is_the_one_compiled(tmp_path):
    copy = tmp_path / "hex.c"
    copy.write_text("#error the mutant copy is compiled\n")
    built = _variant(tmp_path, "--source", f"src/hex.c={copy}")
    assert built.returncode != 0 and "the mutant copy is compiled" in built.stdout + built.stderr


def test_a_header_folder_given_is_searched_before_include(tmp_path):
    (tmp_path / "include").mkdir()
    (tmp_path / "include" / "hex.h").write_text("#error the header copy is compiled\n")
    built = _variant(tmp_path, "--include", str(tmp_path / "include"))
    assert built.returncode != 0 and "the header copy is compiled" in built.stdout + built.stderr


def test_a_source_outside_the_build_is_refused(tmp_path):
    built = _variant(tmp_path, "--source", f"src/absent.c={tmp_path / 'x.c'}")
    assert built.returncode != 0 and "one of the build's sources" in built.stderr


def test_a_shifted_question_reads_the_shifted_state():
    """random16 at the splice's shift reads the random state the case put 0x4000 up, as at the Ghidra addresses it
    reads it there: the same answer, and a different one from the unshifted call on the shifted case"""
    state = bytes([0x12, 0x34, 0x56, 0x78])
    at_ghidra = oracle_call.result("random16", pokes={RANDOM_HIGH: state})
    shifted = oracle_call.result("random16", pokes={RANDOM_HIGH + SHIFT: state}, shift=SHIFT)
    unshifted = oracle_call.result("random16", pokes={RANDOM_HIGH + SHIFT: state})
    assert shifted == at_ghidra and unshifted != at_ghidra


def test_the_shifted_image_is_the_program_moved():
    """the original's text, loaded 0x4000 up, matches the Ghidra load wherever no relocated pointer sits"""
    ghidra, shifted = oracle_call.case_image(), oracle_call.case_image(shift=SHIFT)
    text = range(splice.GHIDRA_TEXT, splice.text_end())
    same = sum(ghidra[a] == shifted[a + SHIFT] for a in text)
    assert same > 0.95 * len(text)
    assert ghidra[splice.GHIDRA_TEXT:splice.GHIDRA_TEXT + SHIFT] != shifted[splice.GHIDRA_TEXT:splice.GHIDRA_TEXT + SHIFT]


# a word or long access off an address register at an odd displacement: an address error on a 68000 when the base is
# even, which Musashi does not raise (docs/gotchas.md, "Alignment"). A heuristic: an odd base register is not seen.
ODD_ACCESS = re.compile(r"\s(?:movea?|cmp|add|sub|tst|clr|and|or|eor)[wl]\s.*%(?:a[0-7]|sp|fp)@\(-?\d*[13579][,)]")
MERGE_PROBE = """
unsigned long get(const unsigned char *at) { return (unsigned long)at[3] << 24 | (unsigned long)at[4] << 16
                                                    | (unsigned long)at[5] << 8 | at[6]; }
void put(unsigned char *at, unsigned short w) { at[3] = (unsigned char)(w >> 8); at[4] = (unsigned char)w; }
"""


def _need_cross(tool):
    if not shutil.which(splice.CROSS + tool):
        pytest.skip(f"no {splice.CROSS}{tool}")


def _odd_accesses(obj):
    listing = subprocess.run([splice.CROSS + "objdump", "-d", str(obj)], capture_output=True, text=True, check=True)
    return [line for line in listing.stdout.splitlines() if ODD_ACCESS.search(line)]


def _probe_accesses(tmp_path, flags):
    source, obj = tmp_path / "probe.c", tmp_path / "probe.o"
    source.write_text(MERGE_PROBE)
    splice.run([splice.CROSS + "gcc", *flags, "-c", str(source), "-o", str(obj)])
    return _odd_accesses(obj)


def test_the_alignment_flags_keep_byte_accesses_apart(tmp_path):
    """GCC 16 joins byte loads and stores into word / long ones at an odd address (the probe: a long read at +3, a word
    store at +3); with the target build's flags it must not"""
    _need_cross("gcc")
    _need_cross("objdump")
    assert len(_probe_accesses(tmp_path, ["-mcpu=68000", "-Os"])) == 2          # the scan sees the merge
    assert not _probe_accesses(tmp_path, splice.CFLAGS)


def test_the_spliced_program_has_no_word_access_at_an_odd_displacement():
    """the linked program, as make test built it (build/splice/splice.elf)"""
    _need_cross("objdump")
    elf = splice.BUILD / "splice.elf"
    if not elf.exists():
        pytest.skip("no spliced build (atari/splice/splice.py)")
    assert not _odd_accesses(elf)


def test_the_cycle_profile_ranks_by_the_median_case(tmp_path):
    """cycle_profile.report: per function the median case's ratio, slowest first; a function whose original ran no
    cycle is named and left out, a waiting one marked, a torn line skipped"""
    import cycle_profile
    lines = [["slow", 100, 400, False, "a"], ["slow", 100, 300, False, "b"], ["slow", 100, 100, False, "c"],
             ["fast", 200, 220, True, "a"], ["empty", 0, 50, False, "a"]]
    (tmp_path / "gw0.jsonl").write_text("".join(json.dumps(line) + "\n" for line in lines) + '["torn", 1')
    text = cycle_profile.report(tmp_path)
    rows = [line.split() for line in text.splitlines() if line.endswith(("slow", "fast~"))]
    assert [row[-1] for row in rows] == ["slow", "fast~"]
    assert rows[0][:4] == ["3.00", "3", "100", "300"]
    assert "no original cycles (left out): empty" in text and "1 unreadable lines skipped" in text
    assert (tmp_path / "report.txt").read_text() == text


# ---- the editor's splice (target.py's EMBLEMES profile): its address map and the paths only it takes ----------------
# FULL.PRG's build never takes them (its map is None), so they are checked here, on FULL.PRG's suite, against the real
# names.txt files: a regression would otherwise show only when an editor case happened to reach the global it broke.
import target                        # noqa: E402

EDITOR_MAP = target.EMBLEMES.address_map()
MOUSE_BUTTONS, EDITOR_MOUSE_BUTTONS = 0x2a19c, 0x14e72      # a global both programs name
FILL_LEFT_MASKS, EDITOR_FILL_LEFT_MASKS = 0x28820, 0x14736  # fill_rect's table, after its code: by routine offset
FULL_MAIN = 0x1013a                                         # main: the same name, two different routines
FONT_POINTER, FONT, EDITOR_FONT = 0x2a604, 0x272b2, 0x12ce6  # text_font, and the font it points to


def test_the_editor_map_takes_a_shared_name_and_the_small_data_base():
    assert EDITOR_MAP.named(MOUSE_BUTTONS) == EDITOR_MOUSE_BUTTONS
    assert EDITOR_MAP.named(target.FULL.a4) == target.EMBLEMES.a4
    assert EDITOR_MAP.named(FONT) == EDITOR_FONT


def test_a_table_inside_a_shared_routine_is_placed_by_offset_but_not_named():
    assert EDITOR_MAP.named(FILL_LEFT_MASKS) is None              # an address the C names goes by name alone
    assert EDITOR_MAP.placed(FILL_LEFT_MASKS) == EDITOR_FILL_LEFT_MASKS


def test_no_offset_in_a_routine_of_the_same_name_laid_out_otherwise():
    assert EDITOR_MAP.routine_offset(FULL_MAIN + 4) is None        # main: 132 bytes against 604
    assert EDITOR_MAP.routine_offset(0x100) is None                # below every routine
    assert EDITOR_MAP.routine_offset(MOUSE_BUTTONS + 1) is None    # DATA, past TEXT's last routine


def test_the_editor_script_keeps_only_what_is_reached_and_discards_the_unplaced(monkeypatch):
    monkeypatch.setattr(splice, "ADDRESS_MAP", EDITOR_MAP)
    script = splice.pinned_script({".fmp.at.0x2a19c": EDITOR_MOUSE_BUTTONS, ".fmp.at.0x2ae30": None})
    assert ".fmp.at.0x2a19c 0x14e72 : { *(.fmp.at.0x2a19c) }" in script   # no KEEP: --gc-sections may drop it
    assert "/DISCARD/ : { *(.fmp.at.0x2ae30) }" in script                  # the link refuses C that reaches it
    assert "KEEP" not in script


def test_an_address_the_c_names_moves_by_name_or_is_refused(monkeypatch):
    monkeypatch.setattr(splice, "ADDRESS_MAP", EDITOR_MAP)
    at = 0x15800
    body = bytearray(at - splice.GHIDRA_TEXT + 4)
    body[at - splice.GHIDRA_TEXT:] = MOUSE_BUTTONS.to_bytes(4, "big")
    assert splice.make_fixups(body, [(at, splice.R_68K_32, splice.ADDRESS_BASE_SYMBOL)], at + 4) == [at - splice.GHIDRA_TEXT]
    assert body[at - splice.GHIDRA_TEXT:] == (EDITOR_MOUSE_BUTTONS - splice.GHIDRA_TEXT).to_bytes(4, "big")
    body[at - splice.GHIDRA_TEXT:] = FILL_LEFT_MASKS.to_bytes(4, "big")    # placed by offset only: no byte check here
    with pytest.raises(SystemExit, match="has no routine or global of that name"):
        splice.make_fixups(body, [(at, splice.R_68K_32, splice.ADDRESS_BASE_SYMBOL)], at + 4)


def test_a_pinned_pointer_the_c_spells_in_full_prg_is_checked_against_the_editor_s(monkeypatch):
    """text_font holds FMP_DATA(the font): the C's FULL.PRG address, moved through the map before the compare"""
    monkeypatch.setattr(splice, "ADDRESS_MAP", EDITOR_MAP)
    editor_pointer = 0x152da
    body = bytearray(editor_pointer - splice.GHIDRA_TEXT + 4)
    body[editor_pointer - splice.GHIDRA_TEXT:] = (EDITOR_FONT - splice.GHIDRA_TEXT).to_bytes(4, "big")
    fixups = {editor_pointer - splice.GHIDRA_TEXT}
    pinned = [(f".fmp.at.{FONT_POINTER:#x}", editor_pointer, FONT.to_bytes(4, "big"),
               {editor_pointer: splice.ADDRESS_BASE_SYMBOL})]
    assert splice.pinned_problems(body, fixups, pinned, len(body) + splice.GHIDRA_TEXT) == []
    wrong = [(name, address, (FONT + 2).to_bytes(4, "big"), relocated) for name, address, _, relocated in pinned]
    assert splice.pinned_problems(body, fixups, wrong, len(body) + splice.GHIDRA_TEXT)


# ---- the editor's wait sites (sched_target.c's editor_site, splice.py's fmp_editor_sites) -------------------------
SITE_DEFINE = re.compile(r"#define\s+(\w+_PC)\s+(0x[0-9a-f]+)u?\b")
FULL_PRG, EDITOR_PRG = target.FULL.original.read_bytes(), target.EMBLEMES.original.read_bytes()
PRG_HEADER_BYTES = 0x1c


def _opcode(prg, address):
    at = address - splice.GHIDRA_TEXT + PRG_HEADER_BYTES
    return prg[at:at + 2]


def test_every_full_prg_wait_site_in_a_shared_routine_moves_to_its_instruction():
    """a site the game's library C rings (an *_PC of include/) inside a routine both programs share lands, moved by
    the table, on the same opcode in the editor's copy -- else the editor's splice would ring the wrong place"""
    rows = EDITOR_MAP.shared_routines()
    checked = 0
    for header in sorted((RECREATE / "include").glob("*.h")):
        for name, value in SITE_DEFINE.findall(header.read_text()):
            pc = int(value, 16)
            row = next((r for r in rows if r[0] <= pc < r[1]), None)
            if row is None:
                continue
            moved = row[2] + pc - row[0]
            assert _opcode(EDITOR_PRG, moved) == _opcode(FULL_PRG, pc), f"{header.name}: {name} ${pc:X} -> ${moved:X}"
            checked += 1
    assert checked, "no FULL.PRG wait site in a shared routine: the check checks nothing"


def test_the_sites_table_reads_back_as_the_c_reads_it(monkeypatch):
    """fmp_editor_sites: the count, then (FULL.PRG entry, end, the editor's entry) longs -- sched_target.c's stride"""
    monkeypatch.setattr(splice, "ADDRESS_MAP", EDITOR_MAP)
    longs = [int(value, 16) if value.startswith("0x") else int(value) for line in splice.editor_sites_source().splitlines()
             if line.strip().startswith(".long") for value in line.split(".long")[1].replace(",", " ").split()]
    rows = EDITOR_MAP.shared_routines()
    assert longs[0] == len(rows) and len(longs) == 1 + 3 * len(rows)
    assert [tuple(longs[1 + 3 * n:4 + 3 * n]) for n in range(len(rows))] == rows
    monkeypatch.setattr(splice, "ADDRESS_MAP", None)
    assert splice.editor_sites_source() == ""                  # FULL.PRG's build: no table
