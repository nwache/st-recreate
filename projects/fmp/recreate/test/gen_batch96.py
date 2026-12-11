"""Case generators for batch 96: the carriers' ore hauls -- ai_plan_ore_haul picks a crab or barge of the current
player's and the ore it fetches (or sends a full one home), ai_ore_haul_step carries the haul on.

Batch 92's scene. The current player owns its astronef; a few of the world's crabs and barges become its carriers,
empty, part- or fully loaded with ore, now and then one aboard the astronef (ai_find_carriers lists it once per intact
turret, and the plan puts the winner down on its path's first step: AI_ACT_UNLOAD or AI_ACT_PLACE_BARGE). The haul
step's cases hold an AI_ORE_HAUL entry {carrier, astronef, ore col, ore row, home col, home row, loaded} -- ore beside
the carrier's reachable hexes (batch 92's _costs), or a full carrier homing on its astronef -- or none, so the plan
makes one. Some entries are dropped on sight (batch 95's breakages). Each step is animated with its sound: batch 92's
_settle schedules the waits' clears.

Ore is put where the image's ORE_BLOCKING_FLAGS (0x0002, the sea's bit after a tide) let it be taken whenever a case
needs the haul to go on: next to a barge on the sea batch 12's land is given, ore lands on blocked water and the
entry is dropped before anything else runs. The forced barge cases sink three steps round its turrets and put the
ore four out (nearer, the barge skips it), so the barge alone wins and is put down first.
"""
from itertools import count

from recreate_kit.batch.cases import case
from gen_batch33 import MAP
from gen_batch7 import neighbours_of
from gen_batch62 import _set
from gen_batch91 import _on_board, _record
from gen_batch92 import _costs, _retide, _scene, _settle
from gen_batch93 import _place, _ring
from world import (ASTRONEF, BARGE, BOARD_ROWS, CARGO, CARRIED, COL, COL2, CRAB, DESTROYED, FLAGS, FREE, G, HEX_FLAGS, HEXES, ORE_FIRST, OWNER, ROW, ROW2,
                   STUCK, TRANSPORTER, TURRET, TYPE, UNIT_MAP, word)

AI_ORE_HAUL = 1
AI_COMMAND_LISTS = 0x2ac8a                         # long per player
AI_HAUL_STOP = 0x2bb00
UNREACHED = 32000
SEA_TILE = 0                                       # TERRAIN_CLASSES[0] = 1, sea
ORE_BLOCKED = 0x0002                               # the image's ORE_BLOCKING_FLAGS word ($290F0): haul_broken drops such ore
SLOTS = {CRAB: 2, BARGE: 4}


def _player(pokes, shift):
    return int.from_bytes(pokes[G["current_player"] + shift], "big")


def _list_address(pokes, shift, player):
    table = pokes[AI_COMMAND_LISTS + shift]
    return int.from_bytes(table[4 * player:4 * player + 4], "big")


def _ore(rng):
    return rng.choice((ORE_FIRST, rng.randrange(ORE_FIRST, 0x100)))


def _load(rng, pokes, carrier, how):
    """the carrier's hold: empty, part loaded with ore, or full of it"""
    slots = SLOTS[_record(pokes, carrier, TYPE)]
    filled = {"empty": 0, "part": rng.randrange(1, slots), "full": slots}[how]
    _set(pokes, carrier, CARGO, [_ore(rng) if slot < filled else 0 for slot in range(4)])


def _turret_hexes(pokes, shift, slot):
    """the hexes of the slot's intact turrets: where an astronef passenger is tried from"""
    table = pokes[G["player_turrets"] + shift]
    turrets = [int.from_bytes(table[6 * slot + 2 * k:6 * slot + 2 * k + 2], "big") for k in range(3)]
    return [_record(pokes, t, COL) * BOARD_ROWS + _record(pokes, t, ROW) for t in turrets if not _record(pokes, t, FLAGS) & DESTROYED]


def _open(pokes, hx):
    """ore on the hex is within reach: none of the image's ORE_BLOCKING_FLAGS in its hex flags"""
    return not int.from_bytes(pokes[HEX_FLAGS][2 * hx:2 * hx + 2], "big") & ORE_BLOCKED


def _ore_off(rng, pokes, hexes, steps, open_only=False):
    """ore on a free hex `steps` steps from one of `hexes` (two: a hex beside it one step away, a near haul); with
    `open_only`, on a hex whose flags let it be taken (as of the last tide); whether any was put"""
    near, edge = set(), {hx for hx in hexes if hx < HEXES}
    for _ in range(steps):
        near |= edge
        edge = {nb for hx in edge for nb in neighbours_of(*divmod(hx, BOARD_ROWS))} - near
    free = [hx for hx in sorted(edge) if not pokes[UNIT_MAP][hx] and (not open_only or _open(pokes, hx))]
    if free:
        units = bytearray(pokes[UNIT_MAP])
        units[rng.choice(free)] = _ore(rng)
        pokes[UNIT_MAP] = bytes(units)
    return bool(free)


def _sea(rng, pokes, hexes, steps=2, density=0.85):
    """sea (terrain tile 0, already in batch 33's drawn range) on most hexes up to `steps` steps around each of
    `hexes`: room for a barge to move on batch 12's mostly land (the caller redoes the tide)"""
    terrain = bytearray(pokes[MAP])
    for hx in hexes:
        if hx >= HEXES:
            continue
        ring = {hx}
        for _ in range(steps):
            ring |= {nb for at in ring for nb in neighbours_of(*divmod(at, BOARD_ROWS))}
        for at in ring:
            if rng.random() < density:
                terrain[at] = SEA_TILE
    pokes[MAP] = bytes(terrain)


def _no_ore(pokes):
    pokes[UNIT_MAP] = bytes(0 if item >= ORE_FIRST else item for item in pokes[UNIT_MAP])


def _off_board(pokes, unit):
    col, row = _record(pokes, unit, COL), _record(pokes, unit, ROW)
    units = bytearray(pokes[UNIT_MAP])
    for hx in {col * BOARD_ROWS + row, _record(pokes, unit, COL2) * BOARD_ROWS + _record(pokes, unit, ROW2)}:
        if hx < HEXES and units[hx] == unit:
            units[hx] = 0
    pokes[UNIT_MAP] = bytes(units)


def _barge_aboard(rng, pokes, player, carriers):
    """a barge for the astronef's hold: one of the carriers, or another of the world's units made one (off the board
    as a passenger, it needs no second hex)"""
    barges = [c for c in carriers if _record(pokes, c, TYPE) == BARGE]
    if barges:
        return rng.choice(barges)
    unit = rng.choice([u for u in range(1, 0x51) if _record(pokes, u, TYPE) not in (TURRET, ASTRONEF) and u not in carriers])
    _set(pokes, unit, TYPE, [BARGE])
    _set(pokes, unit, OWNER, [player])
    carriers.append(unit)
    return unit


def _carriers(rng, pokes, shift, loads=("empty", "empty", "part", "full"), barge_aboard=False):
    """the current player's astronef on the board and its own; a few of the world's crabs and barges its carriers
    (the player's other crabs and barges another player's); now and then one aboard the astronef -- always a barge
    when `barge_aboard`, alone half the time, with sea around the turrets it is tried from"""
    player = _player(pokes, shift)
    astronef = 0x50 + player
    _set(pokes, astronef, OWNER, [player])
    on_board = _on_board(pokes, (CRAB, BARGE))
    for unit in range(1, 0x51):
        if _record(pokes, unit, TYPE) in (CRAB, BARGE) and _record(pokes, unit, OWNER) == player:
            _set(pokes, unit, OWNER, [player % 4 + 1])
    carriers = rng.sample(on_board, min(len(on_board), rng.randint(1, 4)))
    for carrier in carriers:
        _set(pokes, carrier, OWNER, [player])
        _set(pokes, carrier, FLAGS, [FREE])
        _load(rng, pokes, carrier, rng.choice(loads))
    barges = [c for c in carriers if _record(pokes, c, TYPE) == BARGE]
    if barge_aboard or (carriers and rng.random() < 0.35):   # one aboard the astronef: off the board, listed at its turrets
        passenger = _barge_aboard(rng, pokes, player, carriers) if barge_aboard else carriers[0]
        _off_board(pokes, passenger)
        _set(pokes, passenger, FLAGS, [CARRIED | FREE])
        _set(pokes, passenger, TRANSPORTER, [0, astronef])
        _load(rng, pokes, passenger, "empty")
        turret = int.from_bytes(pokes[G["player_turrets"] + shift][6 * player:6 * player + 2], "big")
        _set(pokes, turret, FLAGS, [FREE])        # one intact turret at least: a passenger is listed at each
        turrets = _turret_hexes(pokes, shift, player)
        if barge_aboard and rng.random() < 0.6:   # the barge alone, open sea three steps round its turrets and ore
            for carrier in carriers:              # four out on a hex it can take: the haul is its, put down first
                if carrier != passenger:          # (AI_ACT_PLACE_BARGE) -- nearer ore is a near haul it skips
                    _set(pokes, carrier, OWNER, [player % 4 + 1])
            _sea(rng, pokes, turrets, steps=3, density=1)
            _retide(pokes, shift)
            _ore_off(rng, pokes, turrets, 4, open_only=True)
        else:
            if _record(pokes, passenger, TYPE) == BARGE:
                _sea(rng, pokes, turrets)
            if rng.random() < 0.7:                # ore near a turret (a near haul, which a barge skips) or a step further
                _ore_off(rng, pokes, turrets, rng.choice((2, 2, 3, 4)))
    for barge in barges:
        if rng.random() < 0.7 and not _record(pokes, barge, FLAGS) & CARRIED:
            _sea(rng, pokes, [_record(pokes, barge, COL) * BOARD_ROWS + _record(pokes, barge, ROW)])
    _retide(pokes, shift)
    return player, astronef, carriers


def _standing(pokes, carriers):
    """the carriers on the board (not aboard the astronef)"""
    return [c for c in carriers if not _record(pokes, c, FLAGS) & CARRIED]


@case("ai_plan_ore_haul", count=40, poison=False, max_insns=800_000_000)
def ai_plan_ore_haul(rng, shift):
    for n in count():
        if shift:
            return
        pokes = _scene(rng, shift)
        pick = 1 if n % 3 == 0 else rng.random()  # every third case a barge aboard the astronef
        player, _, carriers = _carriers(rng, pokes, shift, ("empty", "part") if pick < 0.2 else ("empty", "empty", "part", "full"),
                                        barge_aboard=n % 3 == 0)
        if pick < 0.1:                            # no ore, no full carrier: no haul
            _no_ore(pokes)
            _retide(pokes, shift)
        elif pick < 0.2:                          # no carriers
            for carrier in carriers:
                _set(pokes, carrier, OWNER, [player % 4 + 1])
        elif pick < 0.28:                         # no astronef of its own: no haul
            _set(pokes, 0x50 + player, OWNER, [player % 4 + 1])
        elif pick < 0.4 and _standing(pokes, carriers):   # one ore alone, near a carrier: the first (only) ore listed wins
            _no_ore(pokes)
            _retide(pokes, shift)
            near = rng.choice(_standing(pokes, carriers))
            at = _record(pokes, near, COL) * BOARD_ROWS + _record(pokes, near, ROW)
            any(_ore_off(rng, pokes, [at], steps, open_only=True) for steps in (2, 3, 4, 5, 6))   # past a barge's sea
            _retide(pokes, shift)
        pokes[G["action_points"] + shift] = word(rng.choice((0, 1, 2, 4, 8)))
        args = [_list_address(pokes, shift, player)]
        _settle(rng, shift, pokes, "ai_plan_ore_haul", args)
        yield args, pokes


def _ore_target(rng, pokes, shift, carrier, reach, open_only=False):
    """a hex beside which the carrier's route reaches within `reach` steps (now and then one out of reach); with
    `open_only`, never one whose hex flags keep ore out of reach (the entry would be dropped before any load)"""
    start = (_record(pokes, carrier, COL), _record(pokes, carrier, ROW))
    costs = _costs(pokes, shift, carrier, start)
    reached = {hx for hx, cost in enumerate(costs) if 0 <= cost <= reach}
    free = [hx for hx in range(HEXES) if hx not in reached and (not pokes[UNIT_MAP][hx] or pokes[UNIT_MAP][hx] >= ORE_FIRST)
            and (not open_only or _open(pokes, hx))]
    beside = [hx for hx in free if any(nb in reached for nb in neighbours_of(*divmod(hx, BOARD_ROWS)))]
    beyond = [hx for hx in free if all(costs[nb] >= UNREACHED for nb in neighbours_of(*divmod(hx, BOARD_ROWS)))]
    if beyond and not open_only and rng.random() < 0.3:             # out of reach: no route, the haul ends with AI_HAUL_STOP
        return divmod(rng.choice(beyond), BOARD_ROWS)
    return divmod(rng.choice(beside), BOARD_ROWS) if beside else None


def _home(rng, pokes, shift, carrier, astronef):
    """a full crab put down on a free hex a step or two from its astronef's ring -- or, half the time, on the ring
    itself, where the astronef takes the load at once (its hex in the AI_ACT_LOAD)"""
    ring = [hx for hx in _ring(pokes, shift, astronef) if 0 <= hx < HEXES]
    near = {nb for hx in ring for nb in neighbours_of(*divmod(hx, BOARD_ROWS))} | set(ring)
    free = [hx for hx in sorted(near) if not pokes[UNIT_MAP][hx]]
    on_ring = [hx for hx in ring if not pokes[UNIT_MAP][hx] and hx // BOARD_ROWS != hx % BOARD_ROWS]
    if on_ring and rng.random() < 0.5:
        free = on_ring
    if free and _record(pokes, carrier, TYPE) == CRAB:
        _place(pokes, shift, carrier, rng.choice(free))
        _set(pokes, carrier, OWNER, [_player(pokes, shift)])


# the step's cases cycle through these: a plain haul, or one broken or refused in one way
SCENARIOS = ("plain", "ore gone", "plain", "zone", "load", "carrier lost", "plain", "astronef lost", "plain", "stuck", "plain",
             "refused", "load", "no haul")
ORE_SCENARIOS = ("ore gone", "zone", "refused", "load")   # about the ore not yet aboard
BESIDE = ("refused", "load")                      # the carrier already beside its ore: the load tried at once


def _haul_entry(rng, pokes, shift, player, astronef, carrier, scenario):
    """the AI_ORE_HAUL entry for the carrier, the scene set for it and the scenario; (entry, refused)"""
    loaded = 0 if scenario in ORE_SCENARIOS else int(rng.random() < 0.35)
    refused = scenario == "refused"
    if loaded:
        _load(rng, pokes, carrier, "full" if rng.random() < 0.85 else "part")   # part: dropped, a new plan
        _home(rng, pokes, shift, carrier, astronef)
        col = row = 0xff
    else:
        holds = ("empty", "part") if scenario == "load" else ("empty", "empty", "part", "full")
        _load(rng, pokes, carrier, rng.choice(holds))   # full: the load refused, dropped
        at_once = scenario in BESIDE or rng.random() < 0.2   # the ore right beside the carrier: loaded at once
        col, row = _ore_target(rng, pokes, shift, carrier, 0 if at_once else 4, at_once) or (0, 0)
        units = bytearray(pokes[UNIT_MAP])
        units[col * BOARD_ROWS + row] = 0 if scenario == "ore gone" else _ore(rng)
        pokes[UNIT_MAP] = bytes(units)
        _retide(pokes, shift)
        if scenario == "zone":                   # the ore's hex now in another player's zone
            flags = bytearray(pokes[HEX_FLAGS])
            flags[2 * (col * BOARD_ROWS + row) + 1] |= rng.choice((0x10, 0x20, 0x40, 0x80))
            pokes[HEX_FLAGS] = bytes(flags)
    if scenario == "carrier lost":
        _set(pokes, carrier, OWNER, [player % 4 + 1])
    elif scenario == "astronef lost":
        _set(pokes, astronef, OWNER, [player % 4 + 1])
    elif scenario == "stuck":
        _set(pokes, carrier, FLAGS, [STUCK])
    home = (_record(pokes, astronef, COL), _record(pokes, astronef, ROW))
    return bytes([AI_ORE_HAUL, carrier, astronef, col, row, *home, loaded]), refused


@case("ai_ore_haul_step", count=42, poison=False, max_insns=800_000_000)
def ai_ore_haul_step(rng, shift):
    """the haul entry for one of the player's carriers on the board (a barge 40% of the time), or none (15%), so the
    plan makes one; "no haul": none, and no ore nor full carrier to plan one for (AI_HAUL_STOP); "refused": the
    carrier beside the ore with no points left, the load refused and the haul dropped; "load": beside it with room and
    points, the ore loaded and the entry marked so"""
    for n in count():
        if shift:
            return
        scenario = SCENARIOS[n % len(SCENARIOS)]
        pokes = _scene(rng, shift)
        loads = ("empty", "part") if scenario == "no haul" else ("empty", "empty", "part", "full")
        player, astronef, carriers = _carriers(rng, pokes, shift, loads)
        on_board = _standing(pokes, carriers)
        barges = [c for c in on_board if _record(pokes, c, TYPE) == BARGE]
        entry, refused = b"", False
        if scenario == "no haul":
            _no_ore(pokes)
            _retide(pokes, shift)
        elif on_board and (scenario != "plain" or rng.random() < 0.85):
            carrier = rng.choice(barges) if barges and rng.random() < 0.4 else rng.choice(on_board)
            entry, refused = _haul_entry(rng, pokes, shift, player, astronef, carrier, scenario)
        pokes[_list_address(pokes, shift, player)] = entry + bytes(8)
        pokes[AI_HAUL_STOP + shift] = word(0)
        points = (1, 2, 3, 5, 8) if scenario == "load" else (0, 1, 2, 3, 5, 8)
        pokes[G["action_points"] + shift] = word(0 if refused else rng.choice(points))
        _settle(rng, shift, pokes, "ai_ore_haul_step", [])
        yield [], pokes
