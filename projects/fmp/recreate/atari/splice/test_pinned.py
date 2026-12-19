"""splice.pinned_problems, on itself: what makes a native C definition pinned at an original address (include/fmp_at.h)
the original's data there -- its plain bytes equal, its pointers the original's relocated pointers, no original
pointer left a plain number. A synthetic program (no cross toolchain needed), and one end-to-end build of a real FMP_AT
object (skipped without m68k-linux-gnu-gcc)."""
import shutil
import struct
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import splice                                    # noqa: E402

BASE = splice.GHIDRA_TEXT
TABLE = BASE + 0x100                             # a pinned table: a word, then a pointer
TARGET = BASE + 0x200                            # where the original's pointer points
END = BASE + 0x400


def _program():
    body = bytearray(END - BASE)
    struct.pack_into(">HI", body, TABLE - BASE, 0x1234, TARGET - BASE)     # the file holds a pointer text-relative
    return body, {TABLE - BASE + 2}


def _pinned(word=0x1234, pointer=TARGET, relocated=True, address=TABLE):
    return [(f".fmp.at.{address:#x}", address, struct.pack(">HI", word, pointer), {address + 2} if relocated else set())]


def test_the_original_data_passes():
    body, fixups = _program()
    assert splice.pinned_problems(body, fixups, _pinned(), END) == []


def test_a_different_byte_is_refused():
    body, fixups = _program()
    problems = splice.pinned_problems(body, fixups, _pinned(word=0x1235), END)
    assert problems and "not the original's" in problems[0]


def test_a_pointer_elsewhere_is_refused():
    body, fixups = _program()
    assert splice.pinned_problems(body, fixups, _pinned(pointer=TARGET + 2), END)


def test_an_original_pointer_written_as_a_number_is_refused():
    body, fixups = _program()
    problems = splice.pinned_problems(body, fixups, _pinned(pointer=TARGET - BASE, relocated=False), END)
    assert any("the C does not" in p for p in problems)


def test_a_pointer_where_the_original_has_a_number_is_refused():
    body, _ = _program()
    assert splice.pinned_problems(body, set(), _pinned(), END)


def test_a_definition_outside_the_program_is_refused():
    body, fixups = _program()
    problems = splice.pinned_problems(body, fixups, _pinned(address=END - 2), END)
    assert problems and "outside the program" in problems[0]


def test_an_original_pointer_straddling_the_front_edge_is_refused():
    """the original relocates a longword that starts 2 bytes before the definition and ends inside it"""
    body, _ = _program()
    straddling = {TABLE - BASE - 2}
    problems = splice.pinned_problems(body, straddling, [(".fmp.at.x", TABLE, bytes(body[TABLE - BASE:TABLE - BASE + 6]),
                                                          set())], END)
    assert any("the C does not" in p for p in problems)


def test_a_zero_filled_definition_over_the_original_s_bytes_is_refused():
    """a definition the compiler fills with zeros (no initializer) where the original holds data"""
    body, fixups = _program()
    assert splice.pinned_problems(body, fixups, [(".fmp.at.x", TABLE, bytes(6), set())], END)


PROBE_C = """
#include <stdint.h>
#include "fmp_at.h"
FMP_AT(0x2b000) const uint16_t probe_word = 0x1234;
FMP_AT(0x2b004) const uint16_t *const probe_pointer = &probe_word;
FMP_AT(0x2b008) uint8_t probe_zeros[4];
"""


def test_a_pinned_object_end_to_end(tmp_path):
    """a real FMP_AT object through the same steps as the splice: compiled with the splice's flags, its sections found
    (pinned_sections), linked at their addresses (linker_script), read back (read_pinned) and checked against a
    program that holds the same data (pinned_problems), then against one that does not"""
    if shutil.which(splice.CROSS + "gcc") is None:
        pytest.skip("no m68k cross compiler")
    source, obj, elf, script = (tmp_path / name for name in ("probe.c", "probe.o", "probe.elf", "probe.ld"))
    source.write_text(PROBE_C)
    splice.run([splice.CROSS + "gcc", *splice.CFLAGS, "-c", source, "-o", obj])
    pinned = splice.pinned_sections([obj])
    assert pinned == {".fmp.at.0x2b000": 0x2b000, ".fmp.at.0x2b004": 0x2b004, ".fmp.at.0x2b008": 0x2b008}
    script.write_text(splice.linker_script(splice.SPLICE_BASE, pinned).replace("KEEP(*stubs.o(.text)) ", ""))
    splice.run([splice.CROSS + "ld", "-q", "-nostdlib", "-T", script, "-o", elf, obj])
    found = {name: (address, blob, relocated) for name, address, blob, relocated in splice.read_pinned(elf)}
    address, blob, relocated = found[".fmp.at.0x2b004"]
    assert (address, blob, set(relocated)) == (0x2b004, struct.pack(">I", 0x2b000), {0x2b004})
    body = bytearray(splice.SPLICE_BASE - BASE)
    struct.pack_into(">HHI", body, 0x2b000 - BASE, 0x1234, 0, 0x2b000 - BASE)
    pointer_fixup = {0x2b004 - BASE}
    assert splice.pinned_problems(body, pointer_fixup, list(splice.read_pinned(elf)), splice.SPLICE_BASE) == []
    body[0x2b008 - BASE] = 1                    # the zero-filled array over a nonzero byte
    assert splice.pinned_problems(body, pointer_fixup, list(splice.read_pinned(elf)), splice.SPLICE_BASE)
