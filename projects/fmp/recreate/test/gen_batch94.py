"""Case generators for batch 94: the units gathering at the astronefs before take-off -- ai_choose_astronef_move
(the best unit and hex next to an astronef, or every unit a step closer) and ai_return_to_astronefs (the hexes
around the current player's astronefs, then boarding or closing in while points last).

Batch 92's scene with the AI's three move graphs built by the original (batch 34's _with_move_graphs) and the hexes
around the current player's astronef(s) from unit_neighbour_hexes (batch 93's _ring); some carriers hold ore (they
score 2 a piece). Mode 1 moves units a step at a time, mode 0 of ai_return_to_astronefs boards them, each with a
move animation and its sound: batch 92's _settle schedules the sound waits' clears. Host only for the runs that
move (the spliced C's spin loops never see the stores); ai_choose_astronef_move's mode 0 moves nothing.
"""
from recreate_kit.batch.cases import case
from gen_batch8 import GRAPH_STRIDE
from gen_batch62 import _set
from gen_batch92 import SCENE_GRAPHS, _retide, _scene, _scratch, _settle
import oracle_call
from gen_batch91 import _record
from gen_batch93 import _ring
from world import BOARD_COLS, BOARD_ROWS, CARGO, COL, G, HEXES, ORE_FIRST, OWNER, ROW, SLOT, UNIT_MAP, word

PLAN, HEXES_LIST, ASTRONEFS_LIST = 0x54000, 0x54100, 0x54300
PLAN_BYTES, LIST_MAX = 30, 48                      # the caller's frame: 48 hexes and their astronefs


def _move_graphs(pokes, shift):
    """the three move graphs the caller builds first (batch 34's _with_move_graphs, on the shift-aware scratch image)"""
    scratch = _scratch(pokes, shift)
    oracle_call.into(scratch, "ai_build_move_graphs")
    pokes[SCENE_GRAPHS] = bytes(scratch[SCENE_GRAPHS:SCENE_GRAPHS + 6 * GRAPH_STRIDE])


def _to_left_edge(pokes, shift, astronef):
    """the astronef and its turrets moved an even number of columns left (the hex geometry kept), the leftmost turret
    to column 1 or 2, so the ring around the turrets (unit_neighbour_hexes) reaches column 0 -- unless a hex they would
    take is held or off the board; whether the ring now reaches it"""
    slot = _record(pokes, astronef, SLOT)
    turrets = pokes[G["player_turrets"] + shift][6 * slot:6 * slot + 6]
    turrets = [int.from_bytes(turrets[k:k + 2], "big") for k in range(0, 6, 2)]
    group = [u for u in [astronef] + turrets if _record(pokes, u, COL) < BOARD_COLS and _record(pokes, u, ROW) < BOARD_ROWS]
    standing = [_record(pokes, u, COL) for u in turrets if u in group]
    if not standing:
        return False
    left = min(standing)
    distance = left - (2 if left % 2 == 0 else 1)
    units = bytearray(pokes[UNIT_MAP])
    if distance <= 0:
        return left <= 1
    if any(_record(pokes, u, COL) < distance for u in group) \
            or any(units[(_record(pokes, u, COL) - distance) * BOARD_ROWS + _record(pokes, u, ROW)] not in (0, *group) for u in group):
        return False
    for unit in group:
        old = _record(pokes, unit, COL) * BOARD_ROWS + _record(pokes, unit, ROW)
        if units[old] == unit:
            units[old] = 0
    for unit in group:
        _set(pokes, unit, COL, [_record(pokes, unit, COL) - distance])
        units[_record(pokes, unit, COL) * BOARD_ROWS + _record(pokes, unit, ROW)] = unit
    pokes[UNIT_MAP] = bytes(units)
    _retide(pokes, shift)
    return True


def _gathering(rng, shift, edge=False):
    """the scene, the current player owning one astronef or two, ore aboard some of its carriers, the move graphs;
    with `edge`, its first astronef moved to the board's left edge when there is room"""
    pokes = _scene(rng, shift)
    player = int.from_bytes(pokes[G["current_player"] + shift], "big")
    players = int.from_bytes(pokes[G["num_players"] + shift], "big")
    table = pokes[G["player_astronef"] + shift]
    listed = {int.from_bytes(table[2 * p:2 * p + 2], "big") for p in range(1, players + 1)}
    # an astronef the PLAYER_ASTRONEF walk lists (else ai_return_to_astronefs builds no hex list and the original
    # tests an unset frame word), standing on the board
    on_board = [a for a in sorted(listed) if _record(pokes, a, COL) < BOARD_COLS and _record(pokes, a, ROW) < BOARD_ROWS
                and pokes[UNIT_MAP][_record(pokes, a, COL) * BOARD_ROWS + _record(pokes, a, ROW)] == a]
    # with `edge`, two: one astronef's ring cut short at column 0 shows only when a second ring follows it
    owned = rng.sample(on_board, min(len(on_board), 2 if edge else rng.choice((1, 1, 2))))
    for astronef in listed:                       # the player's astronefs are these alone: their rings fill a 48-entry
        _set(pokes, astronef, OWNER, [player if astronef in owned else player % 4 + 1])   # frame list, and more overrun it
    for unit in rng.sample(range(1, 0x51), 12):
        if rng.random() < 0.4:
            _set(pokes, unit, CARGO, [rng.randrange(ORE_FIRST, 0x100), rng.choice((0, rng.randrange(ORE_FIRST, 0x100))), 0, 0])
    if edge and owned:
        _to_left_edge(pokes, shift, owned[0])
    _move_graphs(pokes, shift)
    return pokes, player, owned


def _lists(pokes, shift, owned):
    """the -1-terminated hexes around the owned astronefs and, word for word, the astronef of each"""
    hexes, astronefs = [], []
    for astronef in owned:
        ring = [hx for hx in _ring(pokes, shift, astronef) if 0 <= hx < HEXES]
        hexes += ring
        astronefs += [astronef] * len(ring)
    hexes, astronefs = hexes[:LIST_MAX - 1], astronefs[:LIST_MAX - 1]
    pokes[HEXES_LIST] = b"".join(word(hx // BOARD_ROWS) + word(hx % BOARD_ROWS) for hx in hexes) + word(0xffff) + word(0)
    pokes[ASTRONEFS_LIST] = b"".join(word(a) for a in astronefs) + word(0)


@case("ai_choose_astronef_move", count=40, poison=False, max_insns=800_000_000)
def ai_choose_astronef_move(rng, shift):
    while True:
        mode = rng.choice((0, 0, 1)) if not shift else 0
        pokes, _, owned = _gathering(rng, shift)
        _lists(pokes, shift, owned)
        pokes[PLAN] = bytes(rng.randrange(256) for _ in range(PLAN_BYTES))
        pokes[G["action_points"] + shift] = word(rng.choice((0, 1, 2, 4, 8, 15) if not mode else (0, 1, 2, 4, 6)))
        args = [PLAN, HEXES_LIST, ASTRONEFS_LIST, mode]
        if mode:
            _settle(rng, shift, pokes, "ai_choose_astronef_move", args)
        yield args, pokes


@case("ai_return_to_astronefs", count=20, poison=False, max_insns=800_000_000)
def ai_return_to_astronefs(rng, shift):
    while not shift:
        pokes, _, owned = _gathering(rng, shift, edge=rng.random() < 0.6)   # edge: a ring hex in column 0
        mode = rng.choice((0, 1, 1, 0x100))
        # mode 0 only with no points: a load the astronef refuses leaves its unit beside it at cost 0, chosen again
        # for a 0-step move that spends nothing -- the original loops for ever (the game's own loads never fail there)
        pokes[G["action_points"] + shift] = word(rng.choice((0, 1, 2, 4, 6)) if mode else 0)
        _settle(rng, shift, pokes, "ai_return_to_astronefs", [mode])
        yield [mode], pokes
