"""Differential tests for the computer player's list helpers and path tracing (src/ai_script.c).

All six take C stack arguments and touch only memory, so each case pokes its inputs into scratch areas,
runs the original and the C on the same image, and compares every byte plus the returned D0 where
there is one. Command lists use the game's own size table (opcode 1: 8 bytes, 2: 5, 0: the terminator)
and are followed by noise, so a walk that misses the terminator or a copy one byte long is a
difference. trace_path runs on breadth-first trees built the way path_search builds them.

`poison` (re-run on an image whose oracle-written bytes are pre-poisoned) is off for append and drop:
both overwrite the terminator they first walk to, so a poisoned terminator sends the walk into the noise.
"""
import collections
import ctypes
import random

import harness
from harness import differential, report
import emu

A4 = 0x30e6e
ARGS = emu.STACK_TOP + 4               # first C argument, above the sentinel return address
LIST = 0x60000                         # scratch areas, clear of the program, globals and Malloc arena
COST_MAP, FROM_MAP = 0x62000, 0x63000
COLS, ROWS = 0x64000, 0x64200
UNIT_RECORDS = 0x66000
UNIT_TABLE_PTR = 0x2a940
PATH_STEPS = 0x2b1c2
COMMAND_SIZES = {1: 8, 2: 5}           # the image's table at 0x29e34; every other opcode is 0
COMMAND_ROOM = 0xfa
UNIT_LIST_LEN = 0x49
BOARD_COLS, BOARD_ROWS = 37, 24
UNREACHED_COST, UNREACHED_FROM = 32000, -32000     # path_search's fill (0x7d00 / 0x8300)
NOISE_BYTES = 64

ENTRY = {"find": 0x1fe60, "append": 0x1fe9e, "drop": 0x1ff1e, "first_unit": 0x1f670, "remove": 0x1f6b8,
         "trace": 0x20408}

_u8p = ctypes.POINTER(ctypes.c_uint8)
_lib = harness._lib
_lib.find_ai_command.argtypes = [_u8p, ctypes.c_uint32, ctypes.c_uint16]
_lib.find_ai_command.restype = ctypes.c_uint32
_lib.append_ai_command.argtypes = [_u8p, ctypes.c_uint32, ctypes.c_uint16, ctypes.POINTER(ctypes.c_uint16)]
_lib.append_ai_command.restype = ctypes.c_uint32
_lib.drop_first_ai_command.argtypes = [_u8p, ctypes.c_uint32]
_lib.drop_first_ai_command.restype = None
_lib.first_unit_of_type_in_list.argtypes = [_u8p, ctypes.c_int16, ctypes.c_uint32]
_lib.first_unit_of_type_in_list.restype = ctypes.c_int16
_lib.remove_from_unit_list.argtypes = [_u8p, ctypes.c_uint16, ctypes.c_uint32]
_lib.remove_from_unit_list.restype = None
_lib.trace_path.argtypes = [_u8p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_int16, ctypes.c_uint32, ctypes.c_uint32,
                            ctypes.c_int16]
_lib.trace_path.restype = None


def _w(value):
    return (value & 0xffff).to_bytes(2, "big")


def _l(value):
    return (value & 0xffffffff).to_bytes(4, "big")


def _run(name, args, pokes, glue, label, poison=True):
    diffs, info = differential(ENTRY[name], {"a4": A4, "_pokes": {**pokes, ARGS: args}}, glue, poison=poison)
    assert not diffs, f"{label}\n{report(diffs[:12])}"
    return info


def _command_list(rng, max_used):
    """Random entries of opcodes 1 / 2 up to max_used bytes, the terminator, then noise."""
    out = bytearray()
    while True:
        opcode = rng.choice((1, 2))
        if len(out) + COMMAND_SIZES[opcode] > max_used:
            break
        out += bytes([opcode] + [rng.randrange(256) for _ in range(COMMAND_SIZES[opcode] - 1)])
    return bytes(out) + b"\0" + bytes(rng.randrange(1, 256) for _ in range(NOISE_BYTES))


# ---- find_ai_command $1FE60 ---------------------------------------------------------------------

def _check_find(commands, opcode, label):
    info = _run("find", _l(LIST) + _w(opcode), {LIST: commands},
                lambda lib, buf: lib.find_ai_command(buf, LIST, opcode), label, poison=False)
    assert info["regs"]["d0"] == info["ret"], f"{label}: oracle {info['regs']['d0']:#x}, candidate {info['ret']:#x}"
    return info["ret"]


def test_find_hits_misses_and_the_terminator():
    commands = bytes([2, 9, 1, 2, 0, 1, 7, 3, 4, 5, 6, 7, 8, 0]) + b"\x01" * 8
    assert _check_find(commands, 2, "first entry") == LIST
    assert _check_find(commands, 1, "second entry") == LIST + 5
    assert _check_find(commands, 0, "opcode 0 is the terminator: no hit") == 0
    assert _check_find(commands, 0x101, "a word opcode never matches a byte") == 0
    assert _check_find(b"\0" + commands, 1, "empty list") == 0


def test_find_fuzz():
    rng = random.Random(1990)
    for case in range(200):
        _check_find(_command_list(rng, rng.randrange(0, 260)), rng.choice((0, 1, 2, 3)), f"case {case}")


# ---- append_ai_command $1FE9E -------------------------------------------------------------------

def _check_append(commands, opcode, operands, label):
    words = (ctypes.c_uint16 * max(1, len(operands)))(*operands)
    args = _l(LIST) + _w(opcode) + b"".join(_w(v) for v in operands)
    info = _run("append", args, {LIST: commands}, lambda lib, buf: lib.append_ai_command(buf, LIST, opcode, words),
                label, poison=False)
    assert info["regs"]["d0"] == info["ret"], f"{label}: oracle {info['regs']['d0']:#x}, candidate {info['ret']:#x}"
    return info["ret"]


def test_append_fits_and_refuses_at_the_limit():
    # 245 bytes used: a 5-byte entry still fits (245 + 4 <= 250), an 8-byte one does not (245 + 7 > 250)
    rng = random.Random(7)
    used = bytes([1] * 8) * 30 + bytes([2] * 5)
    assert _check_append(used + b"\0" + bytes(16), 2, [0x1203, 0x3404, 0x5605, 0x7806], "5 bytes at 245") == LIST + 245
    assert _check_append(used + b"\0" + bytes(16), 1, [rng.randrange(0x10000) for _ in range(7)], "8 bytes at 245") == 0
    assert _check_append(b"\0" + bytes(16), 0, [], "opcode 0: one terminator byte, then the terminator") == LIST


def test_append_fuzz():
    rng = random.Random(1991)
    for case in range(200):
        opcode = rng.choice((0, 1, 2))
        operands = [rng.randrange(0x10000) for _ in range(COMMAND_SIZES.get(opcode, 1) - 1)]
        _check_append(_command_list(rng, rng.randrange(0, 260)), opcode, operands, f"case {case}")


# ---- drop_first_ai_command $1FF1E ---------------------------------------------------------------

def test_drop_fuzz():
    rng = random.Random(1992)
    for case in range(200):
        commands = _command_list(rng, rng.choice((0, rng.randrange(0, 260))))
        _run("drop", _l(LIST), {LIST: commands}, lambda lib, buf: lib.drop_first_ai_command(buf, LIST),
             f"case {case}: {commands[:24].hex()}", poison=False)


# ---- first_unit_of_type_in_list $1F670 / remove_from_unit_list $1F6B8 --------------------------

def _unit_records(rng):
    return {UNIT_TABLE_PTR: _l(UNIT_RECORDS),
            UNIT_RECORDS: bytes(b for _ in range(256) for b in (0, 0, rng.randrange(1, 10), 0) + (0,) * 12)}


def test_first_unit_of_type_fuzz():
    rng = random.Random(1993)
    for case in range(200):
        units = bytes(rng.choice((0, rng.randrange(1, 256))) for _ in range(UNIT_LIST_LEN))
        unit_type = rng.choice((rng.randrange(0, 11), units[rng.randrange(UNIT_LIST_LEN)] and 3, 0x105))
        info = _run("first_unit", _w(unit_type) + _l(LIST), {LIST: units, **_unit_records(rng)},
                    lambda lib, buf: lib.first_unit_of_type_in_list(buf, unit_type, LIST), f"case {case}",
                    poison=False)
        oracle = info["regs"]["d0"] & 0xffff
        assert oracle == info["ret"] & 0xffff, f"case {case}: oracle {oracle:#x}, candidate {info['ret']:#x}"


def test_unit_list_last_slot():
    # The only match sits in slot 72, and the empty slots read unit 0's record (type 0 here, never asked
    # for): a walk one slot short misses it.
    units = bytes(UNIT_LIST_LEN - 1) + bytes([0x42]) + bytes([0x42] * 4)
    records = bytearray(256 * 16)
    records[0x42 * 16 + 2] = 6
    pokes = {LIST: units, UNIT_TABLE_PTR: _l(UNIT_RECORDS), UNIT_RECORDS: bytes(records)}
    info = _run("first_unit", _w(6) + _l(LIST), pokes, lambda lib, buf: lib.first_unit_of_type_in_list(buf, 6, LIST),
                "match in the last slot", poison=False)
    assert info["regs"]["d0"] & 0xffff == 0x42 == info["ret"]
    info = _run("remove", _w(0x42) + _l(LIST), pokes, lambda lib, buf: lib.remove_from_unit_list(buf, 0x42, LIST),
                "remove from the last slot, not past it")
    assert UNIT_LIST_LEN - 1 + LIST in info["writes"] and LIST + UNIT_LIST_LEN not in info["writes"]


def test_remove_from_unit_list_fuzz():
    rng = random.Random(1994)
    for case in range(200):
        units = bytes(rng.choice((0, rng.randrange(1, 256), 7)) for _ in range(UNIT_LIST_LEN)) + bytes([7] * 4)
        unit_no = rng.choice((7, units[rng.randrange(UNIT_LIST_LEN)], rng.randrange(256), 0x107))
        info = _run("remove", _w(unit_no) + _l(LIST), {LIST: units},
                    lambda lib, buf: lib.remove_from_unit_list(buf, unit_no, LIST), f"case {case}: unit {unit_no}",
                    poison=unit_no != 0)
        assert info["regs"]["d0"] == 0, f"case {case}: the original returns 0"


# ---- trace_path $20408 --------------------------------------------------------------------------

def _neighbours(hex_index):
    col, row = divmod(hex_index, BOARD_ROWS)
    shift = col & 1                    # odd columns sit half a hex lower
    for dc, dr in ((0, -1), (0, 1), (-1, shift - 1), (-1, shift), (1, shift - 1), (1, shift)):
        c, r = col + dc, row + dr
        if 0 <= c < BOARD_COLS and 0 <= r < BOARD_ROWS:
            yield c * BOARD_ROWS + r


def _search_tree(rng):
    """path_search's output for a random board: costs and from-hexes of a breadth-first search."""
    blocked = {h for h in range(BOARD_COLS * BOARD_ROWS) if rng.random() < 0.3}
    start = rng.choice([h for h in range(BOARD_COLS * BOARD_ROWS) if h not in blocked])
    cost = [UNREACHED_COST] * (BOARD_COLS * BOARD_ROWS)
    came_from = [UNREACHED_FROM] * (BOARD_COLS * BOARD_ROWS)
    cost[start], came_from[start] = 0, 0
    queue = collections.deque([start])
    while queue:
        here = queue.popleft()
        for there in _neighbours(here):
            if there not in blocked and came_from[there] == UNREACHED_FROM:
                cost[there], came_from[there] = cost[here] + 1, here
                queue.append(there)
    return cost, came_from


def test_trace_path_fuzz():
    rng = random.Random(1995)
    for case in range(150):
        cost, came_from = _search_tree(rng)
        reached = [h for h, c in enumerate(cost) if c != UNREACHED_COST]
        target = rng.choice(reached)
        max_steps = rng.choice((0, 1, cost[target], cost[target] + 2, rng.randrange(cost[target] + 1)))
        pokes = {COST_MAP: b"".join(_w(c) for c in cost), FROM_MAP: b"".join(_w(f) for f in came_from),
                 COLS: bytes(rng.randrange(256) for _ in range(0x100)),
                 ROWS: bytes(rng.randrange(256) for _ in range(0x100))}
        args = _l(COST_MAP) + _l(FROM_MAP) + _w(target) + _l(COLS) + _l(ROWS) + _w(max_steps)
        info = _run("trace", args, pokes,
                    lambda lib, buf: lib.trace_path(buf, COST_MAP, FROM_MAP, target, COLS, ROWS, max_steps),
                    f"case {case}: hex {target} cost {cost[target]} max {max_steps}")
        assert PATH_STEPS in info["writes"] or PATH_STEPS + 1 in info["writes"]
