"""Case generators for batch 7: the move graph and its search, pontoon chains, taking an item off a hex."""
import struct

from recreate_kit.batch.cases import case
from world import (BARGE, BOARD_COLS, BOARD_ROWS, CRAB, HEX_FLAGS, HEXES, LAYER, PONTOON_MAP, RECORD, TANK, UNIT_MAP, UNIT_TABLE,
                   UNITS, long, word, world)

COST_MAP, FROM_MAP, LIST_END, NEIGHBOURS, QUEUE = 0x60000, 0x61000, 0x62000, 0x63000, 0x66000
RECT_SRC, RECT_DST = 0x67000, 0x67400
SLOTS = 6
QUEUE_PTR, NEAR_RING, RANDOM_HIGH = 0x2b12a, 0x2a94c, 0x2a15a
NEAR_RING_ENTRIES = 19                 # 80 bytes up to the next list, one entry kept for the terminator
DELTAS_ODD, DELTAS_EVEN = 0x28fa6, 0x28fb2
PONTOON_UNITS = range(0x49, 0x51)
BIG = 4_000_000                        # instruction cap for the whole-board functions


def on_board(col, row, direction):
    """hex_step_on_board, in Python (src/hex.c)."""
    odd, last_col = col & 1, BOARD_COLS - 1
    return (col >= 1 and row < odd + BOARD_ROWS - 2, row < odd + BOARD_ROWS - 2, col < last_col and row < BOARD_ROWS - 1,
            col < last_col and row >= 1, row > odd, col >= 1 and row >= 1)[direction] if 0 <= direction < SLOTS else False


def _deltas():
    import harness
    image = harness.make_image()
    signed = lambda address: struct.unpack(">h", bytes(image[address:address + 2]))[0]   # noqa: E731
    return ([signed(DELTAS_EVEN + 2 * d) for d in range(SLOTS)], [signed(DELTAS_ODD + 2 * d) for d in range(SLOTS)])


DELTAS = None


def neighbours_of(col, row):
    global DELTAS
    DELTAS = DELTAS or _deltas()
    hx = col * BOARD_ROWS + row
    return [hx + DELTAS[col & 1][d] for d in range(SLOTS) if on_board(col, row, d)]


def graph(rng, flags=None, mask=0):
    """(list_end, neighbours) as build_move_graph would write them, with a hex now and then left out at random
    (a blocked hex), so the search meets dead ends."""
    ends, slots = [], [0] * (HEXES * SLOTS)
    for col in range(BOARD_COLS):
        for row in range(BOARD_ROWS):
            hx = col * BOARD_ROWS + row
            at = hx * SLOTS
            for nb in neighbours_of(col, row):
                if rng.random() < 0.15:
                    continue
                slots[at] = nb
                at += 1
            ends.append(at)
    return {LIST_END: b"".join(word(e) for e in ends), NEIGHBOURS: b"".join(word(s) for s in slots)}


def _noise(rng, size):
    return bytes(rng.randrange(256) for _ in range(size))


@case("path_search", count=40, max_insns=BIG)
def path_search(rng, shift):
    while True:
        pokes = graph(rng)
        pokes.update({COST_MAP: _noise(rng, HEXES * 2), FROM_MAP: _noise(rng, HEXES * 2), QUEUE: _noise(rng, HEXES * 2),
                      QUEUE_PTR + shift: long(QUEUE)})
        yield [COST_MAP, FROM_MAP, rng.randrange(HEXES), LIST_END, NEIGHBOURS], pokes


@case("build_move_graph", count=30, max_insns=BIG)
def build_move_graph(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update({LIST_END: _noise(rng, HEXES * 2), NEIGHBOURS: _noise(rng, HEXES * SLOTS * 2)})
        yield [rng.choice((0, 0x4000, 0x4001, 0x40f1, rng.randrange(0x10000))), LIST_END, NEIGHBOURS], pokes


@case("update_move_graph_around", count=200)
def update_move_graph_around(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes.update({LIST_END: _noise(rng, HEXES * 2), NEIGHBOURS: _noise(rng, HEXES * SLOTS * 2)})
        col = rng.choice((0, 1, BOARD_COLS - 1, rng.randrange(BOARD_COLS)))
        row = rng.choice((0, BOARD_ROWS - 1, rng.randrange(BOARD_ROWS)))
        yield [col, row, rng.choice((0, 0x4000, 0x4001, rng.randrange(0x10000))), LIST_END, NEIGHBOURS], pokes


def _pontoon_chains(rng, state, pokes):
    """Chains of pontoons walked hex to hex, some reaching land and some not, units on a few of them."""
    pontoons, unit_map = bytearray(HEXES), bytearray(pokes[UNIT_MAP])
    for _ in range(rng.randint(1, 4)):
        col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
        for _ in range(rng.randint(1, 8)):
            pontoons[col * BOARD_ROWS + row] = rng.choice(PONTOON_UNITS)
            if rng.random() < 0.2:
                unit_map[col * BOARD_ROWS + row] = rng.randrange(1, UNITS)
            nbs = neighbours_of(col, row)
            if not nbs:
                break
            col, row = divmod(rng.choice(nbs), BOARD_ROWS)
    pokes[PONTOON_MAP], pokes[UNIT_MAP] = bytes(pontoons), bytes(unit_map)
    return pokes


@case("adjacent_pontoon", count=200)
def adjacent_pontoon(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes = _pontoon_chains(rng, state, pokes)
        on = [h for h in range(HEXES) if pokes[PONTOON_MAP][h]]
        hx = rng.choice(on) if on and rng.random() < 0.8 else rng.randrange(HEXES)
        yield list(divmod(hx, BOARD_ROWS)), pokes


EDGE_ROW_EVERY, EDGE_ROW_PONTOONS = 4, 6       # drop_unconnected_pontoons: row 0, which random chains seldom reach


@case("drop_unconnected_pontoons", count=40, max_insns=BIG)
def drop_unconnected_pontoons(rng, shift):
    """the chains, and one case in EDGE_ROW_EVERY single pontoons on row 0 too (some with no land beside them): a scan
    that skipped the first row would leave those standing"""
    for number in range(1 << 30):
        state, pokes = world(rng, shift)
        pokes = _pontoon_chains(rng, state, pokes)
        if number % EDGE_ROW_EVERY == 0:
            pontoons = bytearray(pokes[PONTOON_MAP])
            for col in rng.sample(range(BOARD_COLS), EDGE_ROW_PONTOONS):
                pontoons[col * BOARD_ROWS] = rng.choice(PONTOON_UNITS)
            pokes[PONTOON_MAP] = bytes(pontoons)
        yield [], pokes


@case("hex_holds", count=300)
def hex_holds(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        hx = rng.randrange(HEXES)
        item = rng.choice((state.unit_map[hx], pokes[PONTOON_MAP][hx], rng.randrange(256), 0x100 + state.unit_map[hx]))
        yield list(divmod(hx, BOARD_ROWS)) + [item], pokes


@case("take_from_hex", count=200, max_insns=BIG)
def take_from_hex(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes = _pontoon_chains(rng, state, pokes)
        barges = state.units(unit_type=BARGE)
        if barges and rng.random() < 0.3:                            # an astronef taking a barge: both its hexes go
            barge = rng.choice(barges)
            owner = state.records[barge][0] or 1
            mover = state.astronef[owner]
            col, row = state.records[barge][6], state.records[barge][7]
        else:
            mover = rng.choice(state.units(unit_type=rng.choice((CRAB, BARGE, LAYER, TANK))) or [rng.randrange(1, UNITS)])
            col, row = state.records[mover][6], state.records[mover][7]
        ring = [divmod(nb, BOARD_ROWS) for nb in neighbours_of(col, row)] if 0 <= col < BOARD_COLS else []
        if mover in state.astronef.values():
            ring = [(col, row)] + ring                               # the barge's own hex, in the astronef's ring
        ring = (ring + [divmod(rng.randrange(HEXES), BOARD_ROWS) for _ in range(rng.randint(0, 6))])[:NEAR_RING_ENTRIES]
        pokes[NEAR_RING + shift] = b"".join(word(c) + word(r) for c, r in ring) + word(0xffff)
        target = rng.choice(ring) if ring and rng.random() < 0.85 else divmod(rng.randrange(HEXES), BOARD_ROWS)
        if mover in state.astronef.values() and rng.random() < 0.6:
            target = (col, row)
        player = rng.choice((state.records[mover][0], rng.randint(1, 4)))
        if rng.random() < 0.7 and 0 <= target[0] < BOARD_COLS and 0 <= target[1] < BOARD_ROWS:   # an enterable hex
            flags = bytearray(pokes[HEX_FLAGS])
            hx = target[0] * BOARD_ROWS + target[1]
            flags[2 * hx:2 * hx + 2] = word(rng.choice((0, 0, 0x0100, 0x0008)))
            pokes[HEX_FLAGS] = bytes(flags)
        if rng.random() < 0.5 and 0 <= target[0] < BOARD_COLS and 0 <= target[1] < BOARD_ROWS:   # a unit of the player
            hx = target[0] * BOARD_ROWS + target[1]
            unit = state.unit_map[hx]
            if 0 < unit < 0xf0:
                table = bytearray(pokes[UNIT_TABLE])
                table[unit * RECORD] = player & 0xff
                table[unit * RECORD + 4] = rng.choice((2, 2, 1))
                pokes[UNIT_TABLE] = bytes(table)
        yield [target[0], target[1], mover, player], pokes


@case("begin_unit_list_view", count=100)
def begin_unit_list_view(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        rects = [[rng.randrange(8), rng.randrange(200), rng.randrange(200), rng.randrange(150), rng.randrange(150)]
                 for _ in range(rng.randint(0, 6))]
        pokes[RECT_SRC] = b"".join(word(v) for r in rects for v in r) + word(0xffff)
        pokes[RECT_DST] = _noise(rng, 80)
        unit = rng.randrange(1, UNITS)
        yield [rng.randrange(-50, 300), rng.randrange(-50, 200), UNIT_TABLE + unit * RECORD, RECT_DST, RECT_SRC], pokes


DISSOLVE_X, DISSOLVE_Y, DISSOLVE_STEPS = 0x2af08, 0x2b008, 256


@case("init_dissolve_order", count=10, max_insns=BIG)
def init_dissolve_order(rng, shift):
    """the tables seeded with noise first (a game's second order is built over its first), so a fill that skipped an
    entry shows (batch 140)"""
    while True:
        yield [], {RANDOM_HIGH + shift: word(rng.randrange(0x10000)) + word(rng.randrange(0x10000)),
                   DISSOLVE_X + shift: bytes(rng.randrange(256) for _ in range(DISSOLVE_STEPS)),
                   DISSOLVE_Y + shift: bytes(rng.randrange(256) for _ in range(DISSOLVE_STEPS))}
