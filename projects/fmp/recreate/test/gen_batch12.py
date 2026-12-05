"""Case generators for batch 12: plot_pixel, the game-state walker, the .PAK decompressor, the ore run."""
import struct
from pathlib import Path

from recreate_kit.batch.cases import case
from gen_batch8 import GRAPH_STRIDE, GRAPHS
from world import HEX_FLAGS, BOARD_COLS, BOARD_ROWS, COL, FLAGS, LAYER, OWNER, RECORD, ROW, TYPE, UNIT_TABLE, UNITS, long, word, world

SCREEN, SCREEN_BACK = 0x80000, 0x2ab70
BIN = Path(__file__).resolve().parents[2] / "bin"


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


@case("plot_pixel", count=300)
def plot_pixel(rng, shift):
    while True:
        x = rng.choice((rng.randrange(320), rng.randrange(-40, 0), rng.randrange(320, 360), 0, 319, 15, 16))
        y = rng.choice((rng.randrange(200), rng.randrange(-5, 0), 0, 199))
        pokes = {SCREEN_BACK + shift: long(SCREEN + 0x1000), SCREEN: _noise(rng, 32000 + 0x2000)}
        yield [x, y, rng.choice((rng.randrange(16), rng.randrange(-0x8000, 0x8000)))], pokes


# ---- the game-state walker: every variable it moves, as (address, pointer?, size) ----
SAVE_BUFFER, PACK_BYTES, UNPACK_BYTES = 0x2ad4e, 0x1d644, 0x1d66c
STATE = ((0x2ab80, False, 10), (0x2ad8c, False, 0x78), (0x2ac16, True, 0x378), (0x2ac1e, True, 0x378),
         (0x2a940, True, 0x640), (0x2aefa, False, 10), (0x2abfe, False, 10), (0x2ad5a, False, 50),
         (0x2ac08, False, 10), (0x2aca8, False, 10), (0x2ac9e, False, 10), (0x2ac26, False, 0x50))
UNIT_LISTS_PTR, AI_COMMANDS_PTR = 0x2aa90, 0x2ac8a
POINTED = 0x60000                       # where the pointer variables' bytes live, 0x1000 apart
CURSOR = 0x70000


def _state(rng, shift):
    pokes, at = {}, POINTED
    for address, pointer, size in STATE:
        if pointer:
            pokes[address + shift] = long(at)
            pokes[at] = _noise(rng, size)
            at += 0x1000
        else:
            pokes[address + shift] = _noise(rng, size)
    for table, size in ((UNIT_LISTS_PTR, 0x49), (AI_COMMANDS_PTR, 0x100)):
        pointers = [at + 0x200 * p for p in range(4)]
        pokes[table + shift] = long(rng.randrange(1 << 32)) + b"".join(long(p) for p in pointers)
        for p in pointers:
            pokes[p] = _noise(rng, size)
        at += 0x1000
    pokes[CURSOR] = _noise(rng, 0x2000)
    return pokes


@case("walk_game_state", count=40)
def walk_game_state(rng, shift):
    while True:
        yield [CURSOR + rng.randrange(0, 64, 2), rng.choice((PACK_BYTES, UNPACK_BYTES)) + shift], _state(rng, shift)


@case("pack_game_state", count=20)
def pack_game_state(rng, shift):
    while True:
        pokes = _state(rng, shift)
        pokes[SAVE_BUFFER + shift] = long(CURSOR + rng.randrange(0, 64, 2))
        yield [], pokes


@case("unpack_game_state", count=20)
def unpack_game_state(rng, shift):
    while True:
        pokes = _state(rng, shift)
        pokes[SAVE_BUFFER + shift] = long(CURSOR + rng.randrange(0, 64, 2))
        yield [], pokes


# ---- the .PAK decompressor ----
PACKED, OUT, TABLES = 0x58000, 0x80000, 0x7f000   # PACKED clear of the splice's C (project.toml, heap_base)
PAK_FILES = ("CADRE.PAK", "ICONE.PAK", "MAREE.PAK", "GENERIC.PAK", "ECRAN1.PAK", "FMPALET.PAK", "PONDEUSE.PAK")


def _random_stream(rng):
    """Blocks of random dictionaries over random coded bytes (any byte stream decodes), a 255-entry block now
    and then (the index register's high byte) and short raw blocks; the last says no more."""
    blocks = []
    for number in range(rng.randint(1, 4)):
        more = 1 if number < 3 and rng.random() < 0.6 else 0
        if rng.random() < 0.04:                                # a 0 length: the original's dbf copies 65536
            blocks.append(struct.pack("<BBH", 0, 0, 0))
            break
        if rng.random() < 0.2:
            raw = _noise(rng, rng.randrange(1, 60))
            blocks.append(struct.pack("<BBH", 0, more, len(raw)) + raw)
        else:
            entries = rng.choice((1, 2, rng.randint(1, 40), rng.randint(40, 254), 254))   # 255: see pak.h
            symbols = bytes(rng.choice((rng.randrange(256), rng.randrange(8))) for _ in range(entries))
            coded = bytes(rng.choice((rng.choice(symbols), rng.randrange(256))) for _ in range(rng.randrange(0, 120)))
            # pair bytes often the block's own symbols: an entry whose pair holds a byte that is redefined later
            pairs = bytes(rng.choice((rng.choice(symbols), rng.randrange(256))) for _ in range(2 * entries))
            blocks.append(struct.pack("<BBH", entries, more, len(coded)) + symbols + pairs + coded)
        if not more:
            break
    else:
        blocks[-1] = blocks[-1][:1] + b"\0" + blocks[-1][2:]
    return b"".join(blocks)


@case("decompress_pak_data", count=60, max_insns=20_000_000)
def decompress_pak_data(rng, shift):
    files = [(BIN / name).read_bytes()[8:] for name in PAK_FILES]
    number = 0
    while True:
        stream = files[number] if number < len(files) else _random_stream(rng)
        number += 1
        yield [PACKED, OUT, TABLES], {PACKED: stream, TABLES: _noise(rng, 1300)}


# ---- the ore run ----
PATH_COST_MAP_PTR, PATH_FROM_MAP_PTR, PATH_QUEUE_PTR = 0x2b12e, 0x2b132, 0x2b12a
AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS = 0x2b13e, 0x2b264
COST_MAP, FROM_MAP, QUEUE, LIST = 0x50000, 0x51000, 0x52000, 0x53000
ORE_BLOCKING_FLAGS = 0x290f0          # list_ore_hexes' mask (the tank's barred flags, so the layer's moves keep theirs)


# poison=False: the pass would invert the list's terminator, which append_ai_command walks to (an unknown
# opcode has size 0, so the walk never ends)
LAND, WATER, MOUNTAIN, OCCUPIED, OFF_BOARD = 0x1, 0x2, 0x4, 0x8, 0x4000   # hex_flags (tide_terrain_table's values)


def _terrain(state, rng):
    """hex_flags as apply_tide_to_board leaves them: a terrain value per hex (mostly land, some mountain and
    water), OCCUPIED where the unit map holds a unit or ore, a player's bit now and then, the odd columns' last
    half hex off the board. world()'s random words block nearly every hex for a weather layer."""
    flags = []
    for col in range(BOARD_COLS):
        for row in range(BOARD_ROWS):
            value = rng.choice((LAND, LAND, LAND, LAND, MOUNTAIN, WATER, WATER))
            if state.unit_map[col * BOARD_ROWS + row]:
                value |= OCCUPIED
            if rng.random() < 0.05:
                value |= 0x10 << rng.randrange(4)
            if col & 1 and row == BOARD_ROWS - 1:
                value |= OFF_BOARD
            flags.append(value)
    return b"".join(word(v) for v in flags)


@case("ai_plan_ore_run", count=40, poison=False, max_insns=60_000_000)
def ai_plan_ore_run(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        layers = state.units(owner=state.current_player, unit_type=LAYER)
        if not layers and rng.random() < 0.8:                 # most cases with a layer to plan for
            unit = rng.choice([u for u in range(1, 0x51) if state.records[u][TYPE] != LAYER] or [1])
            record = bytearray(pokes[UNIT_TABLE][unit * RECORD:(unit + 1) * RECORD])
            record[OWNER], record[TYPE], record[FLAGS] = state.current_player, LAYER, rng.choice((2, 2, 1, 0x10))
            table = bytearray(pokes[UNIT_TABLE])
            table[unit * RECORD:(unit + 1) * RECORD] = record
            pokes[UNIT_TABLE] = bytes(table)
        if rng.random() < 0.25:                               # what looks like a free layer just past the table
            table = bytearray(pokes[UNIT_TABLE])
            past = bytearray(RECORD)
            past[OWNER], past[TYPE], past[FLAGS] = state.current_player, LAYER, 2
            past[COL], past[ROW] = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
            table[UNITS * RECORD:(UNITS + 1) * RECORD] = past
            pokes[UNIT_TABLE] = bytes(table)
        if rng.random() < 0.85:
            pokes[HEX_FLAGS] = _terrain(state, rng)
        pokes.update({PATH_COST_MAP_PTR + shift: long(COST_MAP), PATH_FROM_MAP_PTR + shift: long(FROM_MAP),
                      PATH_QUEUE_PTR + shift: long(QUEUE), AI_GRAPH_LIST_ENDS + shift: long(GRAPHS),
                      AI_GRAPH_NEIGHBOURS + shift: long(GRAPHS + GRAPH_STRIDE),
                      LIST: bytes(rng.choice(((0,), (2, 5, 6, 7, 0, 0), (1, 1, 2, 3, 4, 5, 6, 7, 0)))),
                      ORE_BLOCKING_FLAGS + shift: word(rng.choice((0, 0x4000, rng.randrange(0x10000))))})
        yield [LIST], pokes
