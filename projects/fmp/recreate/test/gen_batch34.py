"""Case generators for batches 34 and 35: the AI planners."""
from recreate_kit.batch.cases import case
from gen_batch8 import GRAPH_STRIDE, GRAPHS
from gen_batch12 import _terrain, LAND, OCCUPIED, OFF_BOARD, COST_MAP, FROM_MAP, QUEUE, PATH_COST_MAP_PTR, PATH_FROM_MAP_PTR, PATH_QUEUE_PTR
import oracle_call
from gen_batch7 import neighbours_of
from world import BOARD_COLS, BOARD_ROWS, COL, FLAGS, HEX_FLAGS, OWNER, RECORD, ROW, TYPE, UNIT_MAP, UNIT_TABLE, long, word, world

AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS, ACTION_POINTS = 0x2b13e, 0x2b264, 0x2ac12
PLAN = 0x54000
DESTROYED, STUCK, FREE, MOUNTAIN = 0x10, 0x01, 0x02, 0x04


def _ai_maps(shift):
    ends = [GRAPHS + k * 2 * GRAPH_STRIDE for k in range(3)]
    return {PATH_COST_MAP_PTR + shift: long(COST_MAP), PATH_FROM_MAP_PTR + shift: long(FROM_MAP), PATH_QUEUE_PTR + shift: long(QUEUE),
            AI_GRAPH_LIST_ENDS + shift: b"".join(long(e) for e in ends),
            AI_GRAPH_NEIGHBOURS + shift: b"".join(long(e + GRAPH_STRIDE) for e in ends)}


def _open_race(rng, state, pokes, enemy):
    """`enemy`'s astronef without a turret on open ground, and none to three of the player's units free to walk, near it: with
    two or more, some reach it at the same cost, and the plan is then the first hex's, then the first shooter's"""
    pokes[HEX_FLAGS] = b"".join(word(OFF_BOARD if col & 1 and row == BOARD_ROWS - 1 else LAND | (OCCUPIED if state.unit_map[col * BOARD_ROWS + row] else 0))
                                for col in range(BOARD_COLS) for row in range(BOARD_ROWS))
    table = bytearray(pokes[UNIT_TABLE])
    for turret in state.turrets[enemy]:
        table[turret * RECORD + FLAGS] |= DESTROYED
    own = [u for u in range(1, 0x51) if table[u * RECORD + OWNER] == state.current_player and table[u * RECORD + TYPE] in (1, 2, 3)]
    walkers = rng.sample(own, min(len(own), rng.choice((0, 1, 2, 3, 3, 3))))
    for unit in own:
        table[unit * RECORD + FLAGS] = FREE if unit in walkers else STUCK
    pokes[UNIT_TABLE] = bytes(table)
    astronef = state.records[state.astronef[enemy]]
    _gather(rng, state, pokes, walkers, astronef[COL] % BOARD_COLS, astronef[ROW] % (BOARD_ROWS - 1), 5)


@case("ai_plan_astronef_capture", count=90, poison=False, max_insns=200_000_000)
def ai_plan_astronef_capture(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes[HEX_FLAGS] = _terrain(state, rng)  # world()'s random flags box every unit in
        pokes.update(_ai_maps(shift))
        table = bytearray(pokes[UNIT_TABLE])
        for p in state.astronef:                 # some enemies' turrets all destroyed (the case it plans for)
            if p != state.current_player and rng.random() < 0.6:
                for turret in state.turrets[p]:
                    table[turret * RECORD + FLAGS] |= DESTROYED
            if rng.random() < 0.1:               # an astronef gone (owner 0)
                table[state.astronef[p] * RECORD + OWNER] = 0
        pokes[UNIT_TABLE] = bytes(table)
        enemy = rng.choice([p for p in state.astronef if p != state.current_player])
        astronef = state.records[state.astronef[enemy]]
        own = [u for u in range(1, 0x51) if state.records[u][OWNER] == state.current_player and state.records[u][TYPE] in (1, 2, 3)]
        _gather(rng, state, pokes, rng.sample(own, min(len(own), 3)), astronef[COL] % BOARD_COLS, astronef[ROW] % (BOARD_ROWS - 1), 4)
        pokes[ACTION_POINTS + shift] = word(rng.choice((rng.randrange(0, 16), 15, 1, 0, 30)))
        if rng.random() < 0.6:
            _open_race(rng, state, pokes, enemy)
            pokes[ACTION_POINTS + shift] = word(rng.choice((15, 15, 30, 6)))
        pokes[PLAN] = bytes(rng.randrange(256) for _ in range(26))
        yield [PLAN], pokes


SHOOTER_COUNT, SHOOTER_UNITS, CANDIDATE_COLS, CANDIDATE_ROWS = 0x2baee, 0x2b27c, 0x2b678, 0x2b876
AI_TYPE_VALUES_PTR, TYPE_VALUES, CAPTURE_BEST_SCORE = 0x2bac0, 0x55000, 0x2bab0
PATH_MAP_3_PTR, PATH_MAP_4_PTR, MAP_3, MAP_4 = 0x2b136, 0x2b13a, 0x56000, 0x57000


def _near(rng, col, row, reach):
    """a board hex within `reach` columns and rows of (col, row)"""
    return (min(max(col + rng.randint(-reach, reach), 0), BOARD_COLS - 1),
            min(max(row + rng.randint(-reach, reach), 0), BOARD_ROWS - 2))


def _gather(rng, state, pokes, units, col, row, reach):
    """`units` moved onto free hexes near (col, row), the unit map following (their old hexes left as they were)"""
    table, unit_map = bytearray(pokes[UNIT_TABLE]), bytearray(pokes[UNIT_MAP])
    for unit in units:
        for _ in range(20):
            c, r = _near(rng, col, row, reach)
            if not unit_map[c * BOARD_ROWS + r]:
                table[unit * RECORD + COL], table[unit * RECORD + ROW] = c, r
                unit_map[c * BOARD_ROWS + r] = unit
                break
    pokes[UNIT_TABLE], pokes[UNIT_MAP] = bytes(table), bytes(unit_map)


def _mountains(rng, pokes, col, row, most):
    """up to `most` mountain bits around (col, row): the capture bonus's tank-on-a-mountain"""
    flags = bytearray(pokes[HEX_FLAGS])
    for _ in range(rng.randrange(0, most + 1)):
        c, r = _near(rng, col, row, 2)
        flags[(c * BOARD_ROWS + r) * 2 + 1] |= MOUNTAIN
    pokes[HEX_FLAGS] = bytes(flags)


def _with_move_graphs(pokes, shift):
    """the three move graphs the caller builds before ai_plan_capture, made by the original's ai_build_move_graphs
    on a scratch image of this case (the program at the case's shift: oracle_call)"""
    scratch, _ = oracle_call.run("ai_build_move_graphs", pokes=pokes, shift=shift)
    pokes[GRAPHS] = scratch[GRAPHS:GRAPHS + 6 * GRAPH_STRIDE]


@case("ai_plan_capture", count=60, poison=False, max_insns=400_000_000)
def ai_plan_capture(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes[HEX_FLAGS] = _terrain(state, rng)  # world()'s random flags box every unit in
        pokes.update(_ai_maps(shift))
        enemies = [u for u in range(1, 0x51) if state.records[u][OWNER] not in (0, state.current_player)
                   and state.records[u][COL] < BOARD_COLS]
        target = rng.choice(enemies or [1])
        if rng.random() < 0.15:                  # a turret, pontoon or astronef: refused
            target = rng.choice([u for u in range(1, 0x55) if state.records[u][TYPE] in (4, 8, 9)] or [target])
        col, row = state.records[target][COL] % BOARD_COLS, state.records[target][ROW] % (BOARD_ROWS - 1)
        own = [u for u in range(1, 0x51) if state.records[u][OWNER] == state.current_player and state.records[u][TYPE] in (1, 2, 3)]
        shooters = rng.sample(own, min(len(own), rng.randrange(1, 5)))
        bonus = rng.random() < 0.4               # the mountain bonus: tanks all round, mountains about
        if bonus:
            table = bytearray(pokes[UNIT_TABLE])
            for unit in shooters + [target]:
                table[unit * RECORD + TYPE] = 1
            pokes[UNIT_TABLE] = bytes(table)
        _gather(rng, state, pokes, shooters, col, row, rng.choice((2, 3, 4)))
        _mountains(rng, pokes, col, row, 12 if bonus else 4)
        if bonus and rng.random() < 0.6:         # the target itself on a mountain
            flags = bytearray(pokes[HEX_FLAGS])
            flags[(col * BOARD_ROWS + row) * 2 + 1] |= MOUNTAIN
            pokes[HEX_FLAGS] = bytes(flags)
        cols = [rng.choice((-1, -1, -1, _near(rng, col, row, 2)[0])) for _ in shooters]
        rows = [_near(rng, col, row, 2)[1] if c >= 0 else -1 for c in cols]
        pokes.update({SHOOTER_COUNT + shift: word(len(shooters)), SHOOTER_UNITS + shift: b"".join(long(UNIT_TABLE + u * RECORD) for u in shooters) or b"\0",
                      CANDIDATE_COLS + shift: b"".join(word(c) for c in cols) or b"\0", CANDIDATE_ROWS + shift: b"".join(word(r) for r in rows) or b"\0",
                      AI_TYPE_VALUES_PTR + shift: long(TYPE_VALUES), TYPE_VALUES: b"".join(word(rng.randrange(0, 40)) for _ in range(10)),
                      CAPTURE_BEST_SCORE + shift: word(rng.choice((-32000, -32000, rng.randrange(-20, 60)))),
                      PATH_MAP_3_PTR + shift: long(MAP_3), PATH_MAP_4_PTR + shift: long(MAP_4),
                      ACTION_POINTS + shift: word(rng.choice((rng.randrange(2, 16), 15, 10, 25))),
                      PLAN: bytes(rng.randrange(256) for _ in range(30))})
        _with_move_graphs(pokes, shift)
        yield [UNIT_TABLE + target * RECORD, PLAN], pokes


WATER = 0x02                                       # hex_flags: a tank's barred bit (unit_terrain_masks[1])


def _mountain_pair(pokes, shift, target, pair):
    """the tank-pair bonus set up: the two shooters `pair` tanks with shots on two adjacent mountains, 2 and 3 rows
    from the target (in range from a mountain), every other shooter without a shot, no other mountain, the pair's other
    neighbours water, 3 action points and the best score low -- so the bonus pair (no move) is the only plan, and the
    hex2 it reads is a mountain; the move graphs redone. False when the hexes are taken."""
    table, units, flags = bytearray(pokes[UNIT_TABLE]), bytearray(pokes[UNIT_MAP]), bytearray(pokes[HEX_FLAGS])
    col, row = table[target * RECORD + COL], table[target * RECORD + ROW]
    if col >= BOARD_COLS or row >= BOARD_ROWS:
        return False
    rows = (row - 2, row - 3) if row >= 3 else (row + 2, row + 3)
    hexes = [col * BOARD_ROWS + r for r in rows]
    if rows[1] >= BOARD_ROWS - 1 or col in rows or any(units[hx] not in (0, *pair) for hx in hexes):
        return False
    count = int.from_bytes(pokes[SHOOTER_COUNT + shift], "big")
    for k in range(count):
        table[((int.from_bytes(pokes[SHOOTER_UNITS + shift][4 * k:4 * k + 4], "big") - UNIT_TABLE) // RECORD) * RECORD + SHOTS] = 0
    for unit, hx in zip(pair, hexes):
        old = table[unit * RECORD + COL] * BOARD_ROWS + table[unit * RECORD + ROW]
        if old < len(units) and units[old] == unit:
            units[old] = 0
        units[hx] = unit
        at = unit * RECORD
        table[at + TYPE], table[at + SHOTS], table[at + FLAGS] = 1, 2, 0
        table[at + COL], table[at + ROW] = divmod(hx, BOARD_ROWS)
    for hx in range(len(flags) // 2):
        flags[2 * hx + 1] &= ~MOUNTAIN & 0xff
    for hx in hexes:
        flags[2 * hx + 1] |= MOUNTAIN
        for nb in neighbours_of(*divmod(hx, BOARD_ROWS)):
            if nb not in hexes and nb != col * BOARD_ROWS + row:
                flags[2 * nb + 1] |= WATER
    pokes[UNIT_TABLE], pokes[UNIT_MAP], pokes[HEX_FLAGS] = bytes(table), bytes(units), bytes(flags)
    pokes[CANDIDATE_COLS + shift] = b"".join(word(0xffff) for _ in range(count))
    pokes[ACTION_POINTS + shift] = word(3)
    _with_move_graphs(pokes, shift)
    return True


SHOT_BEST_SCORE, GRAPHS_2 = 0x2bab2, 0x88000             # the second move-graph set: three (list_end, neighbours) pairs
AI_GRAPH_LIST_ENDS_2, AI_GRAPH_NEIGHBOURS_2 = 0x2b14a, 0x2b270
SHOTS = 3


# batch 35 shares this file's world-building: ai_plan_shot_at is ai_plan_capture's twin
@case("ai_plan_shot_at", count=60, poison=False, max_insns=600_000_000)
def ai_plan_shot_at(rng, shift):
    captures = ai_plan_capture(rng, shift)
    while True:
        args, pokes = next(captures)
        table = bytearray(pokes[UNIT_TABLE])
        count = int.from_bytes(pokes[SHOOTER_COUNT + shift], "big")
        for k in range(count):                   # shots left, now and then none
            unit = (int.from_bytes(pokes[SHOOTER_UNITS + shift][4 * k:4 * k + 4], "big") - UNIT_TABLE) // RECORD
            table[unit * RECORD + SHOTS] = rng.choice((1, 2, 2, 0))
        if rng.random() < 0.25 and count:        # a turret among the shooters: it fires only from its own hex
            unit = (int.from_bytes(pokes[SHOOTER_UNITS + shift][:4], "big") - UNIT_TABLE) // RECORD
            table[unit * RECORD + TYPE] = 4
        pokes[UNIT_TABLE] = bytes(table)
        if rng.random() < 0.4:                   # tanks with shots and mountains thick about the target: the tank-pair bonus
            for k in range(count):
                unit = (int.from_bytes(pokes[SHOOTER_UNITS + shift][4 * k:4 * k + 4], "big") - UNIT_TABLE) // RECORD
                table[unit * RECORD + TYPE], table[unit * RECORD + SHOTS] = 1, 2
            pokes[UNIT_TABLE] = bytes(table)
            target = (args[0] - UNIT_TABLE) // RECORD
            _mountains(rng, pokes, table[target * RECORD + COL] % BOARD_COLS, table[target * RECORD + ROW] % (BOARD_ROWS - 1), 30)
        best = rng.choice((-32000, -32000, rng.randrange(-30, 40)))
        if count >= 2 and rng.random() < 0.2:
            pair = [(int.from_bytes(pokes[SHOOTER_UNITS + shift][4 * k:4 * k + 4], "big") - UNIT_TABLE) // RECORD for k in (0, 1)]
            if _mountain_pair(pokes, shift, (args[0] - UNIT_TABLE) // RECORD, pair):
                best = -32000
        ends = [GRAPHS_2 + k * 2 * GRAPH_STRIDE for k in range(3)]
        pokes.update({SHOT_BEST_SCORE + shift: word(best),
                      AI_GRAPH_LIST_ENDS_2 + shift: b"".join(long(e) for e in ends),
                      AI_GRAPH_NEIGHBOURS_2 + shift: b"".join(long(e + GRAPH_STRIDE) for e in ends)})
        yield args, pokes
