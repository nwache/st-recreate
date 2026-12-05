"""Case generators for batch 36: the planners' drivers, ai_try_attack and ai_try_capture.

Both scan every unit and run a planner (batches 34-35) on each eligible enemy, so a whole world is too slow:
the current player keeps a few free shooters (the rest stuck), a few enemies stay in play (the rest go to the
reserve, owner 0), and the shooters are gathered round one of them so plans get made.
"""
from recreate_kit.batch.cases import case
from gen_batch12 import _terrain
from gen_batch34 import (_ai_maps, _gather, _mountains, ACTION_POINTS, AI_TYPE_VALUES_PTR, CAPTURE_BEST_SCORE, MAP_3, MAP_4,
                         PATH_MAP_3_PTR, PATH_MAP_4_PTR, TYPE_VALUES)
from gen_batch34 import AI_GRAPH_LIST_ENDS_2, AI_GRAPH_NEIGHBOURS_2, GRAPHS_2, GRAPH_STRIDE, SHOT_BEST_SCORE, SHOTS
from world import BOARD_COLS, BOARD_ROWS, COL, COL2, FLAGS, HEX_FLAGS, OWNER, RECORD, ROW, ROW2, TYPE, UNIT_TABLE, G, long, word, world

STUCK, CARRIED, DESTROYED = 0x01, 0x04, 0x10
SHOOTER_TYPES = (1, 2, 3)
ALLIANCE_ROW = 16


def _driver_world(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        pokes[HEX_FLAGS] = _terrain(state, rng)  # world()'s random flags box every unit in
        pokes.update(_ai_maps(shift))
        player = state.current_player
        own = [u for u in range(1, 0x51) if state.records[u][OWNER] == player and state.records[u][TYPE] in SHOOTER_TYPES
               and state.records[u][COL] < BOARD_COLS]
        enemies = [u for u in range(1, 0x55) if state.records[u][OWNER] not in (0, player) and state.records[u][COL] < BOARD_COLS]
        if len(own) >= 2 and enemies:
            break
    table = bytearray(pokes[UNIT_TABLE])
    shooters = rng.sample(own, min(len(own), rng.choice((1, 2, 3, 3, 4, 4, 4))))   # one alone: under the two-shooter floor
    for unit in own:
        if unit not in shooters:
            table[unit * RECORD + FLAGS] |= STUCK
        else:
            table[unit * RECORD + FLAGS] &= ~(STUCK | DESTROYED)
            table[unit * RECORD + SHOTS] = rng.choice((1, 2, 2, 0))
    refused = (4, 8, 9) if rng.random() < 0.8 else (8, 9)   # mostly not a turret: capture refuses one
    targets = [u for u in enemies if state.records[u][TYPE] not in refused] or enemies
    kept = rng.sample(targets, 1)                # the one the shooters gather round, then a few more
    kept += rng.sample([u for u in enemies if u != kept[0]], min(len(enemies) - 1, rng.randrange(0, 3)))
    for unit in enemies:
        if unit not in kept and table[unit * RECORD + TYPE] != 9:
            table[unit * RECORD + OWNER] = 0
    for unit in kept:                            # now and then carried, a turret destroyed or not
        if rng.random() < 0.1:
            table[unit * RECORD + FLAGS] |= CARRIED
        if table[unit * RECORD + TYPE] == 4:
            table[unit * RECORD + FLAGS] = rng.choice((0, DESTROYED))
    if rng.random() < 0.4:                       # the mountain bonus: tanks all round
        for unit in shooters + kept[:1]:
            if table[unit * RECORD + TYPE] in SHOOTER_TYPES:
                table[unit * RECORD + TYPE] = 1
    pokes[UNIT_TABLE] = bytes(table)
    target = state.records[kept[0]]
    col, row = target[COL] % BOARD_COLS, target[ROW] % (BOARD_ROWS - 1)
    _gather(rng, state, pokes, shooters, col, row, rng.choice((1, 2, 2, 3)))
    _mountains(rng, pokes, col, row, 8)
    if rng.random() < 0.3:                       # one of the kept enemies allied with us
        alliance = bytearray(pokes.get(G["alliance_matrix"] + shift, bytes(0x50)))
        owner = table[rng.choice(kept) * RECORD + OWNER]
        alliance[player * ALLIANCE_ROW + owner * 2 + 1] = 1
        pokes[G["alliance_matrix"] + shift] = bytes(alliance)
    others = [0x10 << (p - 1) for p in range(1, 5) if p != player]   # player p's hex bit, as world's player_bit
    flags = bytearray(pokes[HEX_FLAGS])
    if rng.random() < 0.3:                       # the target's hex bearing another player's bit
        flags[(col * BOARD_ROWS + row) * 2 + 1] |= rng.choice(others)
    for unit in kept:                            # ...or a barge's second hex
        if table[unit * RECORD + TYPE] == 6 and rng.random() < 0.5:
            c2, r2 = table[unit * RECORD + COL2], table[unit * RECORD + ROW2]
            if c2 < BOARD_COLS and r2 < BOARD_ROWS:
                flags[(c2 * BOARD_ROWS + r2) * 2 + 1] |= rng.choice(others)
    pokes[HEX_FLAGS] = bytes(flags)
    ends = [GRAPHS_2 + k * 2 * GRAPH_STRIDE for k in range(3)]
    pokes.update({AI_TYPE_VALUES_PTR + shift: long(TYPE_VALUES), TYPE_VALUES: b"".join(word(rng.randrange(0, 40)) for _ in range(10)),
                  CAPTURE_BEST_SCORE + shift: word(rng.randrange(-32768, 32768)), SHOT_BEST_SCORE + shift: word(rng.randrange(-32768, 32768)),
                  PATH_MAP_3_PTR + shift: long(MAP_3), PATH_MAP_4_PTR + shift: long(MAP_4),
                  ACTION_POINTS + shift: word(rng.choice((rng.randrange(4, 16), rng.randrange(6, 16), rng.randrange(8, 26), 1, 2, 3))),
                  AI_GRAPH_LIST_ENDS_2 + shift: b"".join(long(e) for e in ends),
                  AI_GRAPH_NEIGHBOURS_2 + shift: b"".join(long(e + GRAPH_STRIDE) for e in ends)})
    return pokes


@case("ai_try_attack", count=60, poison=False, max_insns=3_000_000_000)
def ai_try_attack(rng, shift):
    while True:
        yield [], _driver_world(rng, shift)


@case("ai_try_capture", count=60, poison=False, max_insns=3_000_000_000)
def ai_try_capture(rng, shift):
    while True:
        yield [], _driver_world(rng, shift)
