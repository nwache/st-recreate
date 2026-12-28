"""The release program's guarantees, checked in `make test`: it builds from the C without -DFMP_PINNED (a C that names an
address of the original fails here, not only in `make release`), holds no reference to fmp_ghidra_zero, is a well-formed
GEMDOS program (its TEXT / DATA / BSS sizes, every fixup inside TEXT + DATA), and has every global smoke.py pokes. And,
without a build: every FMP_ENTRY names the catalog function whose entry it gives (the pinned build never reads the name,
so a wrong one would surface only in the release link -- or bind the wrong stub). And the release's own font
(include/text_font.h) is the original's, byte for byte (when bin/ holds the game: the build itself needs no file of it)."""
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
sys.path.insert(0, str(HERE))
import splice                                    # noqa: E402
import release                                   # noqa: E402
from target import FULL                          # noqa: E402  the font is FULL.PRG's, whatever FMP_SPLICE_TARGET says
import prg                                       # noqa: E402  (tools/prg.py, on splice.py's path)

FMP_ENTRY_USE = re.compile(r"FMP_ENTRY\((0x[0-9a-f]+)u?,\s*(\w+)\)")
NOT_IN_CATALOG = {"timer_a_idle_irq": 0x24b00}   # entry.S's own: the original's bare rte
FONT_ADDRESS, FONT_BYTES = 0x272b2, 976          # the original's 8x8 font: text.c's FMP_DATA, text_font.h's TEXT_FONT_BYTES
# the release built in a child whose every open under bin/ raises: the build must read no file of the original game
NO_GAME_FILES = """
import runpy, sys
bin_dir, sys.argv = sys.argv[1], sys.argv[2:]    # python -c CODE BIN_DIR release.py ARGS...
def refuse(event, args):
    if event == "open" and isinstance(args[0], str) and args[0].startswith(bin_dir):
        raise PermissionError(f"the release build opened {args[0]}")
sys.addaudithook(refuse)
runpy.run_path(sys.argv[0], run_name="__main__")
"""
SMOKE_GLOBALS = ("ai_hex_scores", "ai_commands", "turn_countdown", "mouse_buttons", "mouse_x", "mouse_y")


def test_every_entry_names_its_function():
    by_name = {f.name: f for f in splice.STUBBED}
    found = []
    for path in sorted([*(splice.RECREATE / "src").glob("*.c"), *(splice.RECREATE / "include").glob("*.h")]):
        for address, name in FMP_ENTRY_USE.findall(path.read_text()):
            found.append(name)
            expected = NOT_IN_CATALOG.get(name) or (by_name[name].entry if name in by_name else None)
            assert expected == int(address, 16), f"{path.name}: FMP_ENTRY({address}, {name}): not that function's entry"
            assert name in NOT_IN_CATALOG or by_name[name].symbol is None, f"{name}: its stub is named by its symbol"
    assert len(found) > 20, "the scan found no FMP_ENTRY: the pattern is stale"


@pytest.fixture(scope="module")
def built(tmp_path_factory):
    build = tmp_path_factory.mktemp("release")
    elf = release.compile_and_link(build)
    image, fixups = release.build_prg(elf)
    return image, fixups, splice.read_elf(elf, release.SECTION)


def test_no_address_of_the_original(built):
    _, _, (_, _, relocations, symbols) = built
    assert not [r for r in relocations if r[2] == splice.ADDRESS_BASE_SYMBOL]
    assert splice.ADDRESS_BASE_SYMBOL not in symbols


def test_a_well_formed_program(built):
    image, fixups, (_, blob, _, _) = built
    head = prg.parse_header(image)
    assert head["tlen"] + head["dlen"] + head["blen"] == len(blob), "the three segments are the link's section"
    assert head["tlen"] % 2 == 0 and head["dlen"] % 2 == 0
    assert len(image) >= splice.PRG_HEADER.size + head["tlen"] + head["dlen"]
    assert fixups and all(0 <= at <= head["tlen"] + head["dlen"] - 4 for at in fixups)
    assert sorted(prg.parse_reloc(image, head)) == sorted(fixups), "the table holds the fixups the build made"
    first = struct.unpack_from(">H", image, splice.PRG_HEADER.size)[0]
    assert first == splice.JMP_ABS_L, "the program starts with entry.S's jump to the start stub"


def test_only_the_stubs_the_program_names_are_linked(built):
    """the stubs are the tests' way into the C: of them the program holds the start's and those whose address it takes
    (FMP_ENTRY), each once in the C, and none of the others nor the functions only they call"""
    _, _, (_, _, relocations, symbols) = built
    linked = {name for name in symbols if name.startswith("fmp_splice_")}
    named = {symbol for _, _, symbol in relocations}
    assert linked and linked <= named, f"stubs nothing names: {sorted(linked - named)}"
    assert len(linked) < len(splice.STUBBED) / 10
    assert "fmp_splice_find_rect_at" not in symbols and "run_emblemes" not in symbols


def test_the_smoke_globals_exist(built):
    _, _, (_, _, _, symbols) = built
    assert [name for name in SMOKE_GLOBALS if name not in symbols] == []


def test_without_ste_the_program_has_none_of_it(built, tmp_path):
    """release.py --no-ste: the same sources, no FMP_STE -- no STE symbol linked (include/ste.h), and a program of its
    own size, smaller than the STE one (the hooks compile away; STATUS.md "The STE's DMA sound" compared it byte for
    byte with the classic program)"""
    with_ste, _, (_, _, _, ste_symbols) = built
    elf = release.compile_and_link(tmp_path, ste=False)
    image, _ = release.build_prg(elf)
    symbols = splice.read_elf(elf, release.SECTION)[3]
    assert [name for name in symbols if name.startswith("ste_")] == []
    assert "ste_detect" in ste_symbols and "ste_key" in ste_symbols
    assert len(image) < len(with_ste)


def test_the_increment_hazard_scan():
    """refuse_increment_hazards' pattern: GCC's miscompile (an (An)+ source, An in the destination's address) is
    caught, in either addressing form; a movem, another register or a register destination is not."""
    hazards = ("\tmovel %a0@+,%a0@(0,%d0:l)", "\tmovew %a1@-,%a1@", "\tmovel %fp@+,%a2@(4,%fp:l)")
    fine = ("\tmovel %a0@+,%a1@+", "\tmoveml %a0@+,%d0-%d7/%a2-%a3", "\tmovel %a0@+,%d0", "\tmoveaw %a0@-,%a0")
    assert all(release.INCREMENT_HAZARD.search(line) for line in hazards)
    assert not any(release.INCREMENT_HAZARD.search(line) for line in fine)


@pytest.mark.skipif(not FULL.original.exists(), reason="the font is compared against the original game's (bin/)")
def test_the_font_is_the_originals(built):
    """text_font.h against FULL.PRG's font at FONT_ADDRESS, in the program the build linked (fmp_data_text_font)"""
    _, _, (base, blob, _, symbols) = built
    ours = blob[symbols["fmp_data_text_font"] - base:][:FONT_BYTES]
    original = splice.load_prg(FULL.original)["body"]
    assert ours == original[FONT_ADDRESS - splice.GHIDRA_TEXT:][:FONT_BYTES]


def test_the_build_reads_no_game_file(built, tmp_path):
    """release.py run as `make release` runs it, every open under bin/ refused: the same program, byte for byte"""
    out = tmp_path / "FULL.PRG"
    env = {key: value for key, value in os.environ.items() if key != "FMP_SPLICE_TARGET"}
    done = subprocess.run([sys.executable, "-c", NO_GAME_FILES, str(FULL.original.parent),
                           str(HERE / "release.py"), "--out", str(out)], env=env, capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    assert out.read_bytes() == built[0]


GAME_FILE_USE = re.compile(r'"(\w+\.(?:pak|spr|son|dep))"')
PAK_USE = re.compile(r'(?:load_pak_resource\(|editor_palette_pak\[\] = )"(\w+)"')


def test_the_start_looks_for_every_file_the_game_loads():
    """src/desktop.c's game_files, looked for on a hard disk before the game starts: the names the C loads, no other"""
    sources = [path for folder in ("src", "include") for path in (splice.RECREATE / folder).glob("*.[ch]") if path.name != "desktop.c"]
    text = "\n".join(path.read_text() for path in sources)
    loaded = {name.upper() for name in GAME_FILE_USE.findall(text)} | {f"{name.upper()}.PAK" for name in PAK_USE.findall(text)}
    desktop = (splice.RECREATE / "src" / "desktop.c").read_text()
    table = desktop[desktop.index("game_files[] = {"):]
    looked_for = set(re.findall(r'"([A-Z0-9]+\.[A-Z]+)"', table[:table.index("};")]))
    assert "DEPLOI00.DEP" in loaded, "the scan found no deployment name: the pattern is stale"
    assert looked_for == loaded - {"DEPLOI00.DEP"}   # the deployments, numbered, apart


@pytest.mark.skipif(not (splice.RECREATE.parent / "bin" / "TOUTSPR.PAK").exists(), reason="bin/ holds no game")
def test_the_start_counts_the_deployments():
    desktop = (splice.RECREATE / "src" / "desktop.c").read_text()
    count = int(re.search(r"#define DEPLOY_FILES\s+(\d+)", desktop).group(1))
    names = sorted(path.name for path in (splice.RECREATE.parent / "bin").glob("DEPLOI*.DEP"))
    assert names == [f"DEPLOI{n:02}.DEP" for n in range(1, count + 1)]
