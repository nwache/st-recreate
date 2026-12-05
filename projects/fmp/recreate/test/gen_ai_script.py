"""Case generators for src/ai_script.c (test/cases.py protocol). The inputs are test_ai_script.py's."""
import test_ai_script as t
from recreate_kit.batch.cases import case
from world import G

NOT_A_BYTE = 0x105                   # a word argument with its high byte set


def _unit_list_pokes(rng, units, shift):
    records = t._unit_records(rng)
    pointer = records.pop(t.UNIT_TABLE_PTR)
    return {t.LIST: units + bytes([7] * 4), G["unit_table"] + shift: pointer, **records}


@case("find_ai_command", count=120, poison=False)
def find_ai_command(rng, shift):
    while True:
        yield [t.LIST, rng.choice((0, 1, 2, 3, NOT_A_BYTE))], {t.LIST: t._command_list(rng, rng.randrange(0, 260))}


@case("append_ai_command", count=120, poison=False)
def append_ai_command(rng, shift):
    while True:
        opcode = rng.choice((0, 1, 2))
        operands = [rng.randrange(0x10000) for _ in range(t.COMMAND_SIZES.get(opcode, 1) - 1)]
        yield [t.LIST, opcode, operands], {t.LIST: t._command_list(rng, rng.randrange(0, 260))}


@case("drop_first_ai_command", count=120, poison=False)
def drop_first_ai_command(rng, shift):
    while True:
        yield [t.LIST], {t.LIST: t._command_list(rng, rng.choice((0, rng.randrange(0, 260))))}


@case("first_unit_of_type_in_list", count=120, poison=False)
def first_unit_of_type_in_list(rng, shift):
    last = bytes(t.UNIT_LIST_LEN - 1) + bytes([0x42])          # first: the only match in the last slot
    pokes = _unit_list_pokes(rng, last, shift)
    records = bytearray(pokes[t.UNIT_RECORDS])
    records[2], records[0x42 * 16 + 2] = 0, 6
    pokes[t.UNIT_RECORDS] = bytes(records)
    yield [6, t.LIST], pokes
    while True:
        units = bytes(rng.choice((0, rng.randrange(1, 256), 7)) for _ in range(t.UNIT_LIST_LEN))
        yield [rng.choice((rng.randrange(0, 11), NOT_A_BYTE)), t.LIST], _unit_list_pokes(rng, units, shift)


@case("remove_from_unit_list", count=120)
def remove_from_unit_list(rng, shift):
    yield [0x42, t.LIST], {t.LIST: bytes(t.UNIT_LIST_LEN - 1) + bytes([0x42] * 5)}
    while True:
        units = bytes(rng.choice((0, rng.randrange(1, 256), 7)) for _ in range(t.UNIT_LIST_LEN))
        yield [rng.choice((7, rng.randrange(256), NOT_A_BYTE + 2)), t.LIST], {t.LIST: units + bytes([7] * 4)}


@case("trace_path", count=60)
def trace_path(rng, shift):
    while True:
        cost, came_from = t._search_tree(rng)
        target = rng.choice([h for h, c in enumerate(cost) if c != t.UNREACHED_COST])
        max_steps = rng.choice((0, cost[target], rng.randrange(cost[target] + 1)))
        pokes = {t.COST_MAP: b"".join(t._w(c) for c in cost), t.FROM_MAP: b"".join(t._w(f) for f in came_from),
                 t.COLS: bytes(rng.randrange(256) for _ in range(0x100)),
                 t.ROWS: bytes(rng.randrange(256) for _ in range(0x100))}
        yield [t.COST_MAP, t.FROM_MAP, target, t.COLS, t.ROWS, max_steps], pokes



