"""Case generators for batch 16: the unit info panels."""
from recreate_kit.batch.cases import case
from world import BARGE, CARGO, CRAB, LAYER, ORE_FIRST, PONTOON, RECORD, SHOTS, TANK, TYPE, UNIT_TABLE, UNITS, long, word, world

SCREEN, SCREEN_BACK, BANK = 0x80000, 0x2ab70, 0x90000
BANK_POINTERS = (0x2b118, 0x2b114, 0x2b108, 0x2b10c)   # frame, shot, ore and unit banks: all one bank here
BANK_ENTRIES = 64                       # every sprite index a panel draws (a pontoon's is 0x38)
RESERVE_FLAGS = 0x2b11c                 # tank, pontoon, crab: words


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


def _bank(rng):
    """BANK_ENTRIES small unmirrored sprites (1-2 groups, 1-8 rows): every index positive, nothing mirrored."""
    blob, offsets = b"", []
    for _ in range(BANK_ENTRIES):
        groups, rows = rng.randint(1, 2), rng.randint(1, 8)
        offsets.append(BANK_ENTRIES * 4 + len(blob))
        blob += bytes((groups, rows)) + _noise(rng, groups * rows * 8)
    return b"".join(long(o) for o in offsets) + blob


def _panel_case(rng, shift, types):
    state, pokes = world(rng, shift)
    pokes.update({SCREEN_BACK + shift: long(SCREEN), SCREEN: _noise(rng, 32000 + 8000), BANK: _bank(rng)})
    pokes.update({pointer + shift: long(BANK) for pointer in BANK_POINTERS})
    pokes[RESERVE_FLAGS + shift] = b"".join(word(rng.choice((0, 1))) for _ in range(3))
    candidates = [u for u in range(1, UNITS) if state.records[u][TYPE] in types] or list(range(1, UNITS))
    unit = rng.choice(candidates)
    if rng.random() < 0.5:                       # a hold of every kind: ore, units of each type, empty slots
        table = bytearray(pokes[UNIT_TABLE])
        record = UNIT_TABLE + unit * RECORD
        others = [u for u in range(1, UNITS) if state.records[u][TYPE] in (TANK, CRAB, LAYER, PONTOON, BARGE)]
        for slot in range(4):
            table[unit * RECORD + CARGO + slot] = rng.choice((0, rng.randrange(ORE_FIRST, 0x100), rng.choice(others or [1])))
        table[unit * RECORD + SHOTS] = rng.choice((0, 1, 2, 3, rng.randrange(6)))
        pokes[UNIT_TABLE] = bytes(table)
    else:
        record = UNIT_TABLE + unit * RECORD
    x, y = rng.randrange(-20, 300), rng.randrange(-20, 190)
    return [x, y, record], pokes


def _panel(name, types):
    @case(name, count=80, max_insns=4_000_000)
    def generator(rng, shift):
        while True:
            yield _panel_case(rng, shift, types)
    return generator


_panel("draw_panel_frame", ())
_panel("draw_combat_unit_panel", (TANK,))
_panel("draw_crab_panel", (CRAB,))
_panel("draw_layer_panel", (LAYER,))
_panel("draw_barge_panel", (BARGE,))
