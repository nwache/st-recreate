"""Case generators for cargo, unit lists and rect tables (src/units.c, ai_tactics.c)."""
from recreate_kit.batch.cases import case
from world import CARGO, CARGO_SLOTS, ORE_FIRST, RECORD, UNIT_TABLE, UNITS, word, world

TEXT = 0x60000
LIST = 0x60400
TABLE_SRC, TABLE_DST = 0x60800, 0x60c00
LIST_SPAN = 0x48


def _unit(rng, shift):
    """A unit record of a random world (its address), with random cargo some of the time."""
    state, pokes = world(rng, shift)
    unit = rng.randrange(1, UNITS)
    address = UNIT_TABLE + unit * RECORD
    if rng.random() < 0.5:
        cargo = bytes(rng.choice((0, 0, rng.randrange(1, 0x55), rng.randrange(ORE_FIRST, 0x100))) for _ in range(4))
        table = bytearray(pokes[UNIT_TABLE])
        table[unit * RECORD + CARGO:unit * RECORD + CARGO + 4] = cargo
        pokes[UNIT_TABLE] = bytes(table)
    return address, pokes


@case("str_length")
def str_length(rng, shift):
    while True:
        text = bytes(rng.randrange(1, 256) for _ in range(rng.choice((0, 1, rng.randrange(80))))) + b"\0"
        yield [TEXT], {TEXT: text + bytes(rng.randrange(256) for _ in range(8))}


FULL_HOLD_EVERY = 8                               # first_free_cargo_slot: one case in 8 a full hold


@case("first_free_cargo_slot")
def first_free_cargo_slot(rng, shift):
    """the random records, and one in FULL_HOLD_EVERY a full hold whose next byte (the next record's first, an
    unused record's 0) is 0: a search that ran one slot past the four would find it free there"""
    for number in range(1 << 30):
        address, pokes = _unit(rng, shift)
        unit = (address - UNIT_TABLE) // RECORD
        if number % FULL_HOLD_EVERY == 0 and unit < UNITS - 1:   # the last record has no next one in the table
            table = bytearray(pokes[UNIT_TABLE])
            table[unit * RECORD + CARGO:unit * RECORD + CARGO + CARGO_SLOTS + 1] = \
                bytes(rng.randrange(1, 0x55) for _ in range(CARGO_SLOTS)) + b"\0"
            pokes[UNIT_TABLE] = bytes(table)
        yield [address], pokes


for _name in ("compact_cargo", "unit_carries_ore", "count_ore_aboard"):
    def _make(rng, shift):
        while True:
            address, pokes = _unit(rng, shift)
            yield [address], pokes
    case(_name)(_make)


def _unit_list(rng):
    kind = rng.random()
    if kind < 0.1:
        values = [rng.randrange(1, 0x55) for _ in range(LIST_SPAN)]
    else:
        values = [rng.choice((0, 0, rng.randrange(1, 0x55))) for _ in range(LIST_SPAN)]
    if not any(values):                                  # an empty list is sort_unit_list's own case (below)
        values[rng.randrange(LIST_SPAN)] = rng.randrange(1, 0x55)
    return bytes(values) + bytes(rng.randrange(256) for _ in range(8))


@case("sort_unit_list")
def sort_unit_list(rng, shift):
    """a list with units; one in ten empty, which the pass runs up to the caller's d5 (include/regs.h): the harness's
    0 here, so nothing moves -- the original's reading, not a refusal"""
    while True:
        empty = rng.random() < 0.1
        yield [LIST], {LIST: bytes(LIST_SPAN) + bytes(rng.randrange(256) for _ in range(8)) if empty else _unit_list(rng)}


@case("count_unit_list")
def count_unit_list(rng, shift):
    while True:
        yield [LIST], {LIST: _unit_list(rng) if rng.random() < 0.9 else bytes(LIST_SPAN + 8)}


@case("translate_rect_table")
def translate_rect_table(rng, shift):
    while True:
        entries = [[rng.randrange(0x7fff)] + [rng.randrange(-400, 400) for _ in range(4)] for _ in range(rng.randrange(8))]
        table = b"".join(word(v) for e in entries for v in e) + word(0xffff) + b"".join(word(rng.randrange(0x10000))
                                                                                         for _ in range(4))
        noise = bytes(rng.randrange(256) for _ in range(len(table) + 20))
        dx, dy = rng.randrange(-0x8000, 0x8000), rng.randrange(-300, 300)
        yield [dx, dy, TABLE_DST, TABLE_SRC], {TABLE_SRC: table, TABLE_DST: noise}
