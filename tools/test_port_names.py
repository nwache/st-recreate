"""Pin ``tools/port_names.py``: a body ports only when its bytes AND its reloc layout match.

Two synthetic .PRGs share one function body laid out at different addresses, so its reloc slot
holds a different pointer in each. The guarded regressions: matching that compares the raw pointer
bytes (no hit at all), matching that ignores the target's fixup table (a look-alike body with no
fixup ports by chance), and pointer propagation that names the wrong target address.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import port_names                                     # noqa: E402
import prg_relayout                                   # noqa: E402

BASE = 0x10000
# link a5,#0 ; move.l <reloc>,-(a7) ; jsr <reloc> ; unlk a5 ; rts
BODY_HEAD = bytes.fromhex("4e550000 2f39".replace(" ", ""))
BODY_MID = bytes.fromhex("4eb9")
BODY_TAIL = bytes.fromhex("4e5d4e75")
VAR_SLOT = len(BODY_HEAD)                        # offset of the data pointer inside the body
CALL_SLOT = VAR_SLOT + 4 + len(BODY_MID)         # offset of the callee pointer
BODY_LEN = CALL_SLOT + 4 + len(BODY_TAIL)
STUB = bytes.fromhex("4e754e71")                 # rts ; nop — the callee, never matched itself
FILL = b"\x4e\x71"                               # nop padding


def _body(var_ptr, call_ptr):
    return BODY_HEAD + struct.pack(">I", var_ptr) + BODY_MID + struct.pack(">I", call_ptr) + BODY_TAIL


def _prg(path, text, data, fixups):
    header = struct.pack(prg_relayout.HEADER_FMT, prg_relayout.PRG_MAGIC, len(text), len(data), 0, 0, 0, 0, 0)
    path.write_bytes(header + text + data + prg_relayout.encode_reloc_table(sorted(fixups)))
    return port_names.Prg(path, BASE)


def _pair(tmp_path, target_fixups=True):
    """src: body at 0, stub at BODY_LEN, var in DATA. dst: same pieces shifted by padding."""
    src_stub = BODY_LEN
    src_text = _body(0, 0) + STUB
    src_var = len(src_text)
    src_text = _body(src_var, src_stub) + STUB
    src = _prg(tmp_path / "src.prg", src_text, b"\0" * 4, {VAR_SLOT, CALL_SLOT})

    pad = FILL * 3
    dst_body = len(pad)
    dst_stub = dst_body + BODY_LEN + len(FILL)
    dst_var = dst_stub + len(STUB)
    dst_text = pad + _body(dst_var, dst_stub) + FILL + STUB
    fixups = {dst_body + VAR_SLOT, dst_body + CALL_SLOT} if target_fixups else set()
    dst = _prg(tmp_path / "dst.prg", dst_text, b"\0" * 4, fixups)

    index = {BASE: ("FUN_body", BODY_LEN), BASE + src_stub: ("FUN_stub", len(STUB))}
    names = {BASE: ("fn", "body"), BASE + src_stub: ("fn", "callee"), BASE + src_var: ("var", "counter")}
    return src, dst, index, names, (BASE + dst_body, BASE + dst_stub, BASE + dst_var)


def test_body_matches_across_relocation_and_propagates_its_pointers(tmp_path):
    src, dst, index, names, (body, stub, var) = _pair(tmp_path)
    lines, _report = port_names.port(src, dst, index, names, {}, min_size=8, shared=False)
    assert lines == ["fn 0x%08x body" % body,
                     "fn 0x%08x callee  # ctx" % stub,
                     "var 0x%08x counter  # ctx" % var]


def test_identical_bytes_without_matching_fixups_do_not_port(tmp_path):
    src, dst, index, names, _addrs = _pair(tmp_path, target_fixups=False)
    lines, _report = port_names.port(src, dst, index, names, {}, min_size=8, shared=False)
    assert lines == []


def test_names_already_in_the_target_map_are_not_reemitted(tmp_path):
    src, dst, index, names, (body, _stub, var) = _pair(tmp_path)
    existing = {body: ("fn", "my_body"), var: ("var", "my_counter")}
    lines, _report = port_names.port(src, dst, index, names, existing, min_size=8, shared=False)
    assert all("body" not in ln.split()[2] and "counter" not in ln for ln in lines)
