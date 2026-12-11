"""The standalone FULL.PRG against the spliced one: the same program, with the original's code taken out.

    make standalone    # builds build/standalone/FULL.PRG, runs this file, then test_splice.py on that program

test_splice.py proves the spliced program equal to the original, function by function, on Musashi. These prove the
standalone one is that program minus every byte the build does not need from the original: built from the same
objects, the same bytes wherever the window keeps something (data, entries, the C), fill everywhere else.
"""
import os
import re
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
sys.path.insert(0, str(HERE))

import splice                                    # noqa: E402
import standalone                                # noqa: E402
import extract_data                              # noqa: E402

STANDALONE_PRG = standalone.BUILD / "FULL.PRG"
SPLICED_PRG = splice.BUILD / "FULL.PRG"
OWN_OBJECTS = {"window.o", "data.o"}             # the standalone's alone: everything else is the splice's too


def _need(*paths):
    for path in paths:
        if not path.is_file():
            pytest.skip(f"{path} is missing: run `make splice` and `make standalone`")


def kept_ranges():
    """[(start, end)] of the window the standalone keeps: its pieces, and the C from WINDOW_END"""
    extents = standalone.section_extents(standalone.window_objects())
    return sorted((a, a + n) for a, n in extents.values()) + [(standalone.WINDOW_END, 1 << 32)]


def test_data_s_and_shadowed_are_current():
    """data.S and shadowed.txt are what extract_data.py writes from the original and the C as it stands"""
    _need(splice.ORIGINAL_PRG, splice.BUILD / "splice.elf")
    result = subprocess.run([sys.executable, str(HERE / "extract_data.py"), "--check"], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr


def test_same_objects_as_the_splice():
    """every object but the window's two is byte for byte the splice's: the C, the runtime, the stubs"""
    _need(STANDALONE_PRG, SPLICED_PRG)
    ours = {p.name for p in standalone.BUILD.glob("*.o")} - OWN_OBJECTS
    assert ours == {p.name for p in splice.BUILD.glob("*.o")}
    differ = [name for name in sorted(ours) if (standalone.BUILD / name).read_bytes() != (splice.BUILD / name).read_bytes()]
    assert not differ, f"objects compiled differently from the splice's: {differ}"


def test_the_splice_with_the_original_code_taken_out():
    """byte for byte the spliced program where the window keeps something; fill everywhere else; the splice's
    fixups less those in what was taken out. The sinks (zeros) and the window's own entries are the exceptions."""
    _need(STANDALONE_PRG, SPLICED_PRG)
    ours, theirs = splice.load_prg(STANDALONE_PRG), splice.load_prg(SPLICED_PRG)
    assert [ours[k] for k in ("tlen", "dlen", "blen", "flags")] == [theirs[k] for k in ("tlen", "dlen", "blen", "flags")]
    body, spliced = ours["body"], theirs["body"]
    kept = kept_ranges()
    sinks = {a for at, (n, _) in standalone.SINKS.items() for a in range(at, at + n)}

    def is_kept(address):
        return any(lo <= address < hi for lo, hi in kept)

    wrong = []
    fill = (standalone.ILLEGAL >> 8, standalone.ILLEGAL & 0xff)
    gap_start = None                  # the linker's FILL starts its pattern over at each gap: a gap after an odd-sized
    for offset in range(len(body)):   # piece (sound.c's 7-byte mfp_saved) begins with the pattern's first byte
        address = offset + standalone.WINDOW
        if address in sinks:
            expected, gap_start = 0, None
        elif is_kept(address):
            expected, gap_start = spliced[offset], None
        elif address < standalone.CODE_END:
            gap_start = address if gap_start is None else gap_start
            expected = fill[(address - gap_start) % 2]
        else:
            expected = 0
        if body[offset] != expected:
            wrong.append(address)
    assert not wrong, f"{len(wrong)} byte(s) unexpected, first at {wrong[0]:#x}"
    expected_fixups = {f for f in theirs["fixups"] if is_kept(f + standalone.WINDOW)
                       and f + standalone.WINDOW not in sinks}
    assert set(ours["fixups"]) == expected_fixups


def test_no_original_code_byte_is_kept():
    """what the window keeps below the original's DATA is data.S's blocks and its own entries, never a block of the
    original's code: every data block lies inside a "not code" block of the listing"""
    _need(STANDALONE_PRG)
    candidates = extract_data.blocks()
    extents = standalone.section_extents(standalone.window_objects())
    for name, (address, size) in extents.items():
        if name.startswith(".fmp.data."):
            assert any(lo <= address and address + size <= hi for lo, hi in candidates), name


def _one_reference(value):
    blob = value.to_bytes(4, "big") + bytes(4)
    return bytes(blob), [(standalone.WINDOW, splice.R_68K_32, splice.ADDRESS_BASE_SYMBOL)]


def test_check_references_refuses_an_address_in_the_gone_code():
    """the build's own check: an address inside the original's code that is no entry, sink or token is refused..."""
    problems = standalone.check_references(*_one_reference(0x10010), {})     # inside begin_unit_list_view's body
    assert problems and "$10010" in problems[0]


def test_check_references_accepts_what_the_window_has():
    """...and accepts a data block from its start to its end pointer, a sink, a token, an entry and the globals"""
    extents = {".fmp.data.260ac": (0x260ac, 0x230)}
    accepted = [0x260ac, 0x260ac + 0x230, 0x27cc8, 0x269f2, 0x1165a, 0x24b00, 0x2a8d0, 0x2bb4c]
    for value in accepted:
        assert not standalone.check_references(*_one_reference(value), extents), hex(value)
    for value in (0x260ab, 0x27cc8 + 14, 0x28e70):          # before the block, past a sink, DATA's dropped jump table
        assert standalone.check_references(*_one_reference(value), extents), hex(value)


def test_the_build_checks_thousands_of_references():
    """the check is not vacuous: the real link hands it every address the C and the data hold. The count falls as the
    C turns native and holds fewer of the original's addresses (2000+ at batch 126, 1717 at batch 140, 917 at batch 155,
    490 at batch 160, 66 at batch 162): a floor, not a figure"""
    _need(STANDALONE_PRG)
    _, _, relocations, _ = splice.read_elf(standalone.BUILD / "standalone.elf", standalone.SECTION)
    held = [r for r in relocations if r[1] == splice.R_68K_32 and r[2] == splice.ADDRESS_BASE_SYMBOL]
    assert len(held) > 50


# Run in a fresh interpreter: an audit hook that refuses to open any of the paths given, then the script as its main
WITHOUT_THE_ORIGINAL = """
import os, runpy, sys
forbidden = [os.path.realpath(p) for p in sys.argv[1].split(os.pathsep)]
def refuse(event, args):
    if event == "open" and isinstance(args[0], (str, bytes, os.PathLike)):
        path = os.path.realpath(os.fsdecode(args[0]))
        if any(path == f or path.startswith(f + os.sep) for f in forbidden):
            raise PermissionError("the standalone build opened " + path)
sys.addaudithook(refuse)
sys.argv = [sys.argv[2], *sys.argv[3:]]
runpy.run_path(sys.argv[0], run_name="__main__")
"""


def forbidden_paths():
    """what the standalone build must not read: the original and the disk's files, the disk images beside the
    repository, the Ghidra project's outputs, and the splice's build (which holds the original's code)"""
    project = splice.PROJECT
    return [project / "bin", project / "listing.asm", project / "names.txt", project / "decomp.c", splice.BUILD,
            *project.parents[2].glob("*.stx"), *project.parents[2].glob("*.st")]


def _hooked(script, *args):
    return subprocess.run([sys.executable, "-c", WITHOUT_THE_ORIGINAL, os.pathsep.join(map(str, forbidden_paths())),
                           str(script), *args], capture_output=True, text=True)


def test_the_hook_refuses(tmp_path):
    """the guard checked on itself: a script that opens the original fails under it"""
    script = tmp_path / "peek.py"
    script.write_text(f"open({str(splice.ORIGINAL_PRG)!r}, 'rb').read(2)\n")
    result = _hooked(script)
    assert result.returncode != 0 and "PermissionError" in result.stderr


def test_builds_without_the_original(tmp_path):
    """standalone.py builds with forbidden_paths() out of reach of its own process, and builds the same bytes as
    `make standalone` did"""
    _need(STANDALONE_PRG)
    result = _hooked(HERE / "standalone.py", "--build", str(tmp_path))
    assert result.returncode == 0, result.stdout + result.stderr
    assert (tmp_path / "FULL.PRG").read_bytes() == STANDALONE_PRG.read_bytes()


def test_the_compiler_reads_no_forbidden_file():
    """the hook sees Python's opens, not gcc's: every file the compiler reads for every source (its dependency list,
    `gcc -M`) is outside forbidden_paths(), and no assembler source pulls in a file by .incbin / .include"""
    sources = [*splice.C_SOURCES, *splice.TARGET_SOURCES, standalone.DATA_S]
    forbidden = [str(p.resolve()) for p in forbidden_paths()]
    for source in sources:
        deps = subprocess.run([splice.CROSS + "gcc", *splice.CFLAGS, "-M", str(source)], capture_output=True,
                              text=True, check=True).stdout.replace("\\\n", " ").split()[1:]
        bad = [d for d in deps if any(str(Path(d).resolve()).startswith(f) for f in forbidden)]
        assert not bad, f"{source.name} reads {bad}"
    for source in sources:
        if source.suffix == ".S":
            assert not re.search(r"^\s*\.(incbin|include)\b", source.read_text(), re.M), source.name
