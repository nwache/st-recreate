"""Case generators for batch 26: remove_item_at, destroy_item_at, compact_player_slots."""
import harness
from recreate_kit.batch.cases import case
from world import BOARD_COLS, BOARD_ROWS, COL, PONTOON, PONTOON_MAP, ROW, RECORD, TYPE, UNIT_TABLE, UNITS, long, word, world

SLOT_USED, PLAYER_NAMES, EMBLEM_SPRITES = 0x2bad8, 0x29104, 0x2ad56
EMBLEMS = 0x60000                      # a pak container: four long offsets, then 0x202-byte entries
BIG = 20_000_000


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


@case("remove_item_at", count=60, max_insns=BIG)
def remove_item_at(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        yield [UNIT_TABLE + rng.randrange(1, UNITS) * RECORD], pokes


@case("destroy_item_at", count=80, max_insns=BIG)
def destroy_item_at(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        unit = rng.randrange(1, UNITS)
        col, row = state.records[unit][COL], state.records[unit][ROW]
        if rng.random() < 0.3:
            col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
        item = state.unit_map[col * BOARD_ROWS + row] or rng.choice((unit, 0xf3))
        if rng.random() < 0.3:                   # a pontoon lying on the hex (world() rarely puts one there)
            pontoons = bytearray(pokes[PONTOON_MAP])
            pontoons[col * BOARD_ROWS + row] = rng.choice([u for u in range(1, UNITS) if state.records[u][TYPE] == PONTOON] or [unit])
            pokes[PONTOON_MAP] = bytes(pontoons)
        yield [col, row, rng.choice((item, item, 0xf1, 0xf0, unit))], pokes


@case("compact_player_slots", count=40)
def compact_player_slots(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        # the four flags, then setup_slot (non-zero in the game): a fifth slot read or cleared would show
        pokes[SLOT_USED + shift] = b"".join(word(rng.choice((0, 1))) for _ in range(4)) + word(rng.randrange(1, 5))
        pokes[PLAYER_NAMES + shift] = _noise(rng, 32 * 5)
        offsets = [16 + 0x210 * n for n in range(4)]
        pokes[EMBLEMS] = b"".join(long(o) for o in offsets) + _noise(rng, 0x210 * 4)
        pokes[EMBLEM_SPRITES + shift] = long(EMBLEMS)
        pokes[harness.OS_RANDOM_VALUE] = long(rng.randrange(1 << 24))
        yield [], pokes
