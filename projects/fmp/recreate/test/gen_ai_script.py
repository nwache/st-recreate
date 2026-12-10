"""Case generators for src/ai_script.c (test/cases.py protocol): pinned inputs first (the limits and the terminator, once
the hand-written battery test_ai_script.py's), then random ones from ai_script_inputs.py."""
import ai_script_inputs as inputs
from recreate_kit.batch.cases import case
from world import G

NOT_A_BYTE = 0x105                   # a word argument with its high byte set
LIST_ROOM_LONGEST = 260              # a random list's bytes before its terminator: past the 250 append allows
FULL_8 = 30                          # 30 eight-byte entries and one of five: 245 bytes used, where a 5-byte entry still
                                     # fits (245 + 4 <= 250) and an 8-byte one does not (245 + 7 > 250)
SLACK = 16
LAST_SLOT_UNIT, LAST_SLOT_TYPE = 0x42, 6


def _unit_list_pokes(rng, units, shift):
    records = inputs.unit_records(rng)
    pointer = records.pop(inputs.UNIT_TABLE_PTR)
    return {inputs.LIST: units + bytes([7] * 4), G["unit_table"] + shift: pointer, **records}


def _random_list(rng):
    return inputs.command_list(rng, rng.randrange(0, LIST_ROOM_LONGEST))


@case("find_ai_command", count=120, poison=False)
def find_ai_command(rng, shift):
    commands = bytes([2, 9, 1, 2, 0, 1, 7, 3, 4, 5, 6, 7, 8, 0]) + b"\x01" * 8
    # the first entry, the second, opcode 0 (the terminator: never a hit), a word opcode (never matches a byte), and an
    # empty list
    for opcode, listed in ((2, commands), (1, commands), (0, commands), (0x101, commands), (1, b"\0" + commands)):
        yield [inputs.LIST, opcode], {inputs.LIST: listed}
    while True:
        yield [inputs.LIST, rng.choice((0, 1, 2, 3, NOT_A_BYTE))], {inputs.LIST: _random_list(rng)}


@case("append_ai_command", count=120, poison=False)
def append_ai_command(rng, shift):
    full = bytes([1] * inputs.COMMAND_SIZES[1]) * FULL_8 + bytes([2] * inputs.COMMAND_SIZES[2]) + b"\0" + bytes(SLACK)
    yield [inputs.LIST, 2, [0x1203, 0x3404, 0x5605, 0x7806]], {inputs.LIST: full}           # fits at 245
    yield [inputs.LIST, 1, [rng.randrange(0x10000) for _ in range(7)]], {inputs.LIST: full}  # refused at 245
    yield [inputs.LIST, 0, []], {inputs.LIST: b"\0" + bytes(SLACK)}         # opcode 0: one byte, then the terminator
    while True:
        opcode = rng.choice((0, 1, 2))
        operands = [rng.randrange(0x10000) for _ in range(inputs.COMMAND_SIZES.get(opcode, 1) - 1)]
        yield [inputs.LIST, opcode, operands], {inputs.LIST: _random_list(rng)}


@case("drop_first_ai_command", count=120, poison=False)
def drop_first_ai_command(rng, shift):
    while True:
        yield [inputs.LIST], {inputs.LIST: inputs.command_list(rng, rng.choice((0, rng.randrange(0, LIST_ROOM_LONGEST))))}


@case("first_unit_of_type_in_list", count=120, poison=False)
def first_unit_of_type_in_list(rng, shift):
    # the only match in the last slot, the empty slots reading unit 0's record (a type never asked for): a walk one slot
    # short misses it
    last = bytes(inputs.UNIT_LIST_LEN - 1) + bytes([LAST_SLOT_UNIT])
    pokes = _unit_list_pokes(rng, last, shift)
    records = bytearray(pokes[inputs.UNIT_RECORDS])
    records[inputs.UNIT_TYPE] = 0
    records[LAST_SLOT_UNIT * inputs.UNIT_RECORD_BYTES + inputs.UNIT_TYPE] = LAST_SLOT_TYPE
    pokes[inputs.UNIT_RECORDS] = bytes(records)
    yield [LAST_SLOT_TYPE, inputs.LIST], pokes
    # ...and no match in the list, the byte past it naming a unit of that type: a walk one slot long finds it
    pokes = _unit_list_pokes(rng, bytes(inputs.UNIT_LIST_LEN), shift)
    records = bytearray(pokes[inputs.UNIT_RECORDS])
    records[inputs.UNIT_TYPE] = 0
    records[LAST_SLOT_UNIT * inputs.UNIT_RECORD_BYTES + inputs.UNIT_TYPE] = LAST_SLOT_TYPE
    pokes[inputs.UNIT_RECORDS] = bytes(records)
    pokes[inputs.LIST] = bytes(inputs.UNIT_LIST_LEN) + bytes([LAST_SLOT_UNIT]) + bytes([7] * 3)   # in place of the first 7
    yield [LAST_SLOT_TYPE, inputs.LIST], pokes
    while True:
        units = bytes(rng.choice((0, rng.randrange(1, 256), 7)) for _ in range(inputs.UNIT_LIST_LEN))
        yield [rng.choice((rng.randrange(0, 11), NOT_A_BYTE)), inputs.LIST], _unit_list_pokes(rng, units, shift)


@case("remove_from_unit_list", count=120)
def remove_from_unit_list(rng, shift):
    # from the last slot, not past it (the four bytes after the list hold the unit too)
    yield [LAST_SLOT_UNIT, inputs.LIST], {inputs.LIST: bytes(inputs.UNIT_LIST_LEN - 1) + bytes([LAST_SLOT_UNIT] * 5)}
    while True:
        units = bytes(rng.choice((0, rng.randrange(1, 256), 7)) for _ in range(inputs.UNIT_LIST_LEN))
        yield [rng.choice((7, rng.randrange(256), NOT_A_BYTE + 2)), inputs.LIST], {inputs.LIST: units + bytes([7] * 4)}


@case("trace_path", count=60)
def trace_path(rng, shift):
    while True:
        cost, came_from = inputs.search_tree(rng)
        target = rng.choice([h for h, c in enumerate(cost) if c != inputs.UNREACHED_COST])
        # no step, one, exactly the path, past it, part of it
        max_steps = rng.choice((0, 1, cost[target], cost[target] + 2, rng.randrange(cost[target] + 1)))
        pokes = {inputs.COST_MAP: b"".join(inputs.word(c) for c in cost),
                 inputs.FROM_MAP: b"".join(inputs.word(f) for f in came_from),
                 inputs.COLS: bytes(rng.randrange(256) for _ in range(0x100)),
                 inputs.ROWS: bytes(rng.randrange(256) for _ in range(0x100))}
        yield [inputs.COST_MAP, inputs.FROM_MAP, target, inputs.COLS, inputs.ROWS, max_steps], pokes
