"""Inputs for the computer player's list helpers and path tracing (src/ai_script.c), as the original builds them: command
lists in the game's own size table, unit lists over a record table, and path_search's breadth-first trees. Shared by
gen_ai_script.py and gen_misc.py; formerly the hand-written battery test_ai_script.py, whose pinned inputs are now
gen_ai_script's first cases.

Command lists use the game's sizes (opcode 1: 8 bytes, 2: 5, 0: the terminator) and are followed by noise, so a walk
that misses the terminator or a copy one byte long is a difference.
"""
import collections

LIST = 0x60000                         # scratch areas, clear of the program, globals and Malloc arena
COST_MAP, FROM_MAP = 0x62000, 0x63000
COLS, ROWS = 0x64000, 0x64200
UNIT_RECORDS = 0x66000
UNIT_TABLE_PTR = 0x2a940
COMMAND_SIZES = {1: 8, 2: 5}           # the image's table at 0x29e34; every other opcode is 0
UNIT_LIST_LEN = 0x49
UNIT_RECORD_BYTES = 16
UNIT_RECORDS_COUNT = 256
UNIT_TYPE = 2                          # a record's type byte
BOARD_COLS, BOARD_ROWS = 37, 24
UNREACHED_COST, UNREACHED_FROM = 32000, -32000     # path_search's fill (0x7d00 / 0x8300)
NOISE_BYTES = 64
BLOCKED_SHARE = 0.3                    # hexes a search tree's board blocks


def word(value):
    return (value & 0xffff).to_bytes(2, "big")


def long(value):
    return (value & 0xffffffff).to_bytes(4, "big")


def command_list(rng, max_used):
    """Random entries of opcodes 1 / 2 up to max_used bytes, the terminator, then noise."""
    out = bytearray()
    while True:
        opcode = rng.choice((1, 2))
        if len(out) + COMMAND_SIZES[opcode] > max_used:
            break
        out += bytes([opcode] + [rng.randrange(256) for _ in range(COMMAND_SIZES[opcode] - 1)])
    return bytes(out) + b"\0" + bytes(rng.randrange(1, 256) for _ in range(NOISE_BYTES))


def unit_records(rng):
    """the unit table pointer and a record table of random types 1..9"""
    record = (lambda: bytes((0, 0, rng.randrange(1, 10), 0)) + bytes(UNIT_RECORD_BYTES - 4))
    return {UNIT_TABLE_PTR: long(UNIT_RECORDS), UNIT_RECORDS: b"".join(record() for _ in range(UNIT_RECORDS_COUNT))}


def _neighbours(hex_index):
    col, row = divmod(hex_index, BOARD_ROWS)
    odd = col & 1                      # odd columns sit half a hex lower
    for dc, dr in ((0, -1), (0, 1), (-1, odd - 1), (-1, odd), (1, odd - 1), (1, odd)):
        c, r = col + dc, row + dr
        if 0 <= c < BOARD_COLS and 0 <= r < BOARD_ROWS:
            yield c * BOARD_ROWS + r


def search_tree(rng):
    """path_search's output for a random board: costs and from-hexes of a breadth-first search."""
    hexes = BOARD_COLS * BOARD_ROWS
    blocked = {h for h in range(hexes) if rng.random() < BLOCKED_SHARE}
    start = rng.choice([h for h in range(hexes) if h not in blocked])
    cost = [UNREACHED_COST] * hexes
    came_from = [UNREACHED_FROM] * hexes
    cost[start], came_from[start] = 0, 0
    queue = collections.deque([start])
    while queue:
        here = queue.popleft()
        for there in _neighbours(here):
            if there not in blocked and came_from[there] == UNREACHED_FROM:
                cost[there], came_from[there] = cost[here] + 1, here
                queue.append(there)
    return cost, came_from
