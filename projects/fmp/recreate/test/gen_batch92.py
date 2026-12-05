"""Case generators for batch 92: the AI's plan executors -- a unit routed along its shortest path and moved there
(ai_move_unit_to; ai_move_avoiding_fire around an enemy's fire zone), then the planned action (ai_exec_board_astronef,
ai_exec_fire, ai_exec_capture, ai_exec_astronef_capture).

Batch 61's board scene with batch 12's terrain flags (mostly land; world()'s random flags block nearly every hex),
batch 34's path maps, the screen swaps on batch 38's repeating tick (every ai_run_action redraws the board). A unit of
the world's sets out from its own hex towards a hex a few columns and rows off; now and then it is carried (unloaded
onto the route's first step first). The action points cover a short route, or run out on the way. The capture plans
keep points enough for the take-over after both moves: its sound is waited out by schedule, and a take-over refused
for want of points would leave those stores unused (run_ai_command's own cases cover the refusal). The astronef
capture is batch 87's scene (its end of game included: catalog `stop`). Host only, the capture plans: their waits are
the kit's scheduled stores.
"""
import ctypes
from types import SimpleNamespace

import harness
import catalog
from recreate_kit.batch import cases
import emu  # noqa: E402  (on the path once harness is imported)
from recreate_kit.harness import _seed_candidate_sched  # noqa: E402  (the run's schedule, armed in the candidate)

from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch12 import _terrain
from gen_batch8 import GRAPH_STRIDE
from gen_batch34 import AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS, MAP_3, MAP_4, PATH_MAP_3_PTR, PATH_MAP_4_PTR, _ai_maps
from gen_batch38 import _flip
from gen_batch61 import FLASH_SPRITES, _board
from gen_batch62 import _set
from gen_batch87 import capture_scene
from gen_batch91 import CAPTURE_DONE_WAIT_PC, CAPTURE_SOUND_WAIT_PC, _on_board, _record
from gen_batch16 import BANK
from gen_batch60 import SAMPLE_PLAYING
from world import (BOARD_COLS, BOARD_ROWS, BOAT, CARRIED, COL, CRAB, FLAGS, G, HEX_FLAGS, HEXES, LAYER, OWNER, RECORD, ROW,
                   SUPER_TANK, TANK, TRANSPORTER, TURRET, TYPE, UNIT_MAP, UNIT_TABLE, UNITS, long, word)

PLAN = 0x54000
SCENE_GRAPHS = 0xe0000                             # three (list_end, neighbours) pairs, GRAPH_STRIDE apart (clear of _flip's FRONT)
PROGRAM_LO, PROGRAM_HI = 0x10000, 0x31000         # the program and its a4 globals (Ghidra addresses)
SOUND_WAIT_PCS = (0x24948, 0x2495e, 0x249aa, CAPTURE_SOUND_WAIT_PC, CAPTURE_DONE_WAIT_PC)   # play_sample's three, the take-over's
POLL_MAX, SETTLE_ROUNDS = 4096, 24                 # os.h OS_SCHED_POLL_MAX: a site the kit gave up on
GRAPH_SCRATCH, ROUTE_NEIGHBOURS = 0x90000, 16000    # _costs' move graph, in its scratch image only
HEX_FLAGS_PTR, FIRE_ZONE_PTR, OTHER_PLAYERS_BITS, TYPE_BARRED = 0x2ac1a, 0x2ad52, 0x2ae04, 0x290ee
OFF_BOARD_OR_OCCUPIED, UNREACHED = 0x4008, 32000
harness._lib.build_move_graph.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_int16, ctypes.c_uint32, ctypes.c_uint32]
harness._lib.path_search.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint32, ctypes.c_uint32, ctypes.c_int16, ctypes.c_uint32,
                                     ctypes.c_uint32]
harness._lib.mark_fire_zone.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint32]
PLAN_BYTES = 30
MOVERS = (TANK, SUPER_TANK, BOAT, CRAB, LAYER)


def _scratch(pokes, shift=0):
    """the C's view of this case: a candidate image of its pokes (the seeds left out). The host C reads the program's
    globals where they are unshifted, so a splice case's (moved by `shift`) are moved back"""
    def at(addr):
        return addr - shift if PROGRAM_LO + shift <= addr < PROGRAM_HI + shift else addr
    return harness.candidate_image(harness.make_image({at(k): v for k, v in pokes.items() if isinstance(k, int)}))


def _scene(rng, shift, pokes=None):
    """batch 61's board (or the given scene) with the path maps, and the hex flags apply_tide_to_board makes of it --
    every command redoes the tide, so a route planned on other flags would not be the route the run takes"""
    pokes = pokes if pokes is not None else _board(rng, shift)
    pokes[HEX_FLAGS] = _terrain(SimpleNamespace(unit_map=pokes[UNIT_MAP]), rng)
    pokes.update({**_ai_maps(shift), PATH_MAP_3_PTR + shift: long(MAP_3), PATH_MAP_4_PTR + shift: long(MAP_4)})
    # the AI's three move graphs clear of the terrain map and the world (batch 8's $63000.. runs over both)
    pokes.update({AI_GRAPH_LIST_ENDS + shift: b"".join(long(SCENE_GRAPHS + k * 2 * GRAPH_STRIDE) for k in range(3)),
                  AI_GRAPH_NEIGHBOURS + shift: b"".join(long(SCENE_GRAPHS + k * 2 * GRAPH_STRIDE + GRAPH_STRIDE) for k in range(3))})
    _retide(pokes, shift)
    return pokes


def _retide(pokes, shift):
    """the hex flags as the tide leaves them (apply_tide_to_board's C, itself tested against the original)"""
    scratch = _scratch(pokes, shift)
    harness._lib.apply_tide_to_board(scratch)
    pokes[HEX_FLAGS] = bytes(scratch[HEX_FLAGS:HEX_FLAGS + 2 * HEXES])


def _towards(rng, col, row, reach):
    return (min(max(col + rng.randint(-reach, reach), 0), BOARD_COLS - 1),
            min(max(row + rng.randint(-reach, reach), 0), BOARD_ROWS - 2))


def _costs(pokes, shift, unit, start, enemy=None):
    """the route's cost map from hex `start` for `unit`, as route_and_move searches it -- the C's move graph and
    path_search (each tested against the original) on a scratch image of this case, the enemy's fire zone overlaid
    first when it can shoot"""
    scratch = _scratch(pokes, shift)
    if enemy is not None and scratch[UNIT_TABLE + enemy * RECORD + TYPE] <= TURRET:
        flags = int.from_bytes(bytes(scratch[HEX_FLAGS_PTR:HEX_FLAGS_PTR + 4]), "big")
        overlay = int.from_bytes(bytes(scratch[FIRE_ZONE_PTR:FIRE_ZONE_PTR + 4]), "big")
        scratch[overlay:overlay + 2 * HEXES] = scratch[flags:flags + 2 * HEXES]
        scratch[HEX_FLAGS_PTR:HEX_FLAGS_PTR + 4] = long(overlay)
        harness._lib.mark_fire_zone(scratch, UNIT_TABLE + enemy * RECORD)
    player = int.from_bytes(pokes[G["current_player"] + shift], "big")
    others = int.from_bytes(bytes(scratch[OTHER_PLAYERS_BITS + 2 * player:OTHER_PLAYERS_BITS + 2 * player + 2]), "big")
    unit_type = scratch[UNIT_TABLE + unit * RECORD + TYPE]
    barred = int.from_bytes(bytes(scratch[TYPE_BARRED + 2 * unit_type:TYPE_BARRED + 2 * unit_type + 2]), "big")
    mask = (barred | others | OFF_BOARD_OR_OCCUPIED) & 0xffff
    harness._lib.build_move_graph(scratch, mask - 0x10000 if mask & 0x8000 else mask, GRAPH_SCRATCH, GRAPH_SCRATCH + ROUTE_NEIGHBOURS)
    harness._lib.path_search(scratch, MAP_3, MAP_4, start[0] * BOARD_ROWS + start[1], GRAPH_SCRATCH, GRAPH_SCRATCH + ROUTE_NEIGHBOURS)
    return [int.from_bytes(bytes(scratch[MAP_3 + 2 * hx:MAP_3 + 2 * hx + 2]), "big", signed=True) for hx in range(HEXES)]


def _target(rng, pokes, shift, unit, start, enemy=None, taken=()):
    """a hex the route reaches (an unreachable one would send the move along a garbage path, which the real planners
    never ask for and whose animation never ends): mostly within 3 steps (now and then 5), the action points cutting some short"""
    costs = _costs(pokes, shift, unit, start, enemy)
    near = [hx for hx, cost in enumerate(costs) if 0 <= cost <= 3 and hx not in taken]
    far = [hx for hx, cost in enumerate(costs) if 3 < cost <= 5 and hx not in taken]   # longer routes: animations past the budget
    pick = rng.choice(far) if far and rng.random() < 0.2 else rng.choice(near)
    return divmod(pick, BOARD_ROWS)


def _mover(rng, pokes, shift, carried_too=True, enemy=None, after=None):
    """(unit, from hex, to hex): a unit of the world's on its hex, a target the route reaches; now and then carried"""
    unit = rng.choice(_on_board(pokes, MOVERS) or [1])
    col, row = _record(pokes, unit, COL), _record(pokes, unit, ROW)
    if carried_too and rng.random() < 0.15:      # aboard a transporter: unloaded onto the route's first step first,
        _set(pokes, unit, FLAGS, [CARRIED])      # and off the board (its hex free, so the second route may cross it)
        _set(pokes, unit, TRANSPORTER, [0, rng.choice([u for u in range(1, UNITS) if u != unit])])
        hx = col * BOARD_ROWS + row
        pokes[UNIT_MAP] = pokes[UNIT_MAP][:hx] + b"\0" + pokes[UNIT_MAP][hx + 1:]
        _retide(pokes, shift)
    taken = set()
    if after:                                     # the first unit's route ends on its hex: keep the second's apart
        taken = {after[2][0] * BOARD_ROWS + after[2][1]}
    return unit, (col, row), _target(rng, pokes, shift, unit, (col, row), enemy, taken)


def _plan(rng, pokes, target, first, second=None, bonus=0):
    """the plan record: its target, leftover points, the units' records and their hexes (set out from, planned)"""
    plan = bytearray(rng.randrange(256) for _ in range(PLAN_BYTES))
    unit, start, hex_ = first
    unit2, start2, hex2 = second or (rng.randrange(1, UNITS), (0, 0), (0, 0))
    plan[2:14] = word(target) + word(bonus) + long(UNIT_TABLE + unit * RECORD) + long(UNIT_TABLE + unit2 * RECORD)
    plan[14:30] = word(hex_[0]) + word(hex_[1]) + word(hex2[0]) + word(hex2[1]) + word(start[0]) + word(start[1]) + word(start2[0]) + word(start2[1])
    pokes[PLAN] = bytes(plan)


def _points(rng, pokes, shift, low, high):
    pokes[G["action_points"] + shift] = word(rng.randint(low, high))


def _finish(rng, shift, pokes):
    _flip(rng, shift, pokes, ticking=True)


def _settle(rng, shift, pokes, name, args):
    """the screen swaps' tick, and SAMPLE_PLAYING cleared at each sound wait the run spins at. Every sound starts
    a sample the oracle's missing IRQ never ends, so the next one (play_sample cuts it and waits) and the take-over's
    waits each need a clear. Where they fall depends on the routes, so the case's own C finds them: run on a scratch
    image of the case, a site whose wait runs to the kit's poll cap is given a clear at its next arrival, until none
    does."""
    _finish(rng, shift, pokes)
    base, swap_sites = pokes[SCHEDULE], set(pokes[WAIT_SITES])
    sites = sorted(swap_sites | set(SOUND_WAIT_PCS))
    function = catalog.BY_NAME[name]
    bound = cases.bind(harness._lib, function)
    clears = []
    for _ in range(SETTLE_ROUNDS):
        scratch = _scratch(pokes, shift)
        _seed_candidate_sched(emu.schedule_entries(base + clears), sites)
        bound(scratch, *cases.c_arguments(function, args))
        polls = {pc: harness._lib.g_sched_site_polls(i) for i, pc in enumerate(sites)}
        spun = [pc for pc in SOUND_WAIT_PCS if polls[pc] >= POLL_MAX]
        if not spun:
            break
        pc = spun[0]                              # the kit's cap is per site: the spinning wait is that site's next --
        nth = 1 + sum(entry["pc"] == pc for entry in clears)   # every wait there finds a sound playing, and exits at its clear
        clears.append({"pc": pc, "nth": nth, "addr": SAMPLE_PLAYING, "width": 2, "value": 0})
    swapped = any(polls[pc] for pc in swap_sites)
    pokes[SCHEDULE] = (base if swapped else []) + clears   # a tick the run never uses is refused
    pokes[WAIT_SITES] = sorted((swap_sites if swapped else set()) | {pc for pc in SOUND_WAIT_PCS if polls[pc]})


def _moved(pokes, shift, mover):
    """the case as the first unit's route leaves it: off its hex, on its target, the tide redone"""
    unit, (col, row), (to_col, to_row) = mover
    after = dict(pokes)
    units = bytearray(after[UNIT_MAP])
    units[col * BOARD_ROWS + row], units[to_col * BOARD_ROWS + to_row] = 0, unit
    after[UNIT_MAP] = bytes(units)
    table = bytearray(after[UNIT_TABLE])
    table[unit * RECORD + COL], table[unit * RECORD + ROW] = to_col, to_row
    after[UNIT_TABLE] = bytes(table)
    _retide(after, shift)
    return after


def _two_movers(rng, pokes, shift, enemy=None):
    """the plan's two units: the second's target one its route reaches once the first stands on its own"""
    first = _mover(rng, pokes, shift, carried_too=False)
    unit, (col, row), _ = second = _mover(rng, pokes, shift, carried_too=False, enemy=enemy, after=first)
    if unit == first[0]:
        return first, second
    return first, (unit, (col, row), _target(rng, _moved(pokes, shift, first), shift, unit, (col, row), enemy,
                                             {first[2][0] * BOARD_ROWS + first[2][1]}))


@case("ai_move_unit_to", count=60, poison=False, max_insns=800_000_000)
def ai_move_unit_to(rng, shift):
    while True:
        pokes = _scene(rng, shift)
        unit, (col, row), (to_col, to_row) = _mover(rng, pokes, shift)
        _points(rng, pokes, shift, 0, 4)
        _finish(rng, shift, pokes)
        yield [UNIT_TABLE + unit * RECORD, col, row, to_col, to_row], pokes


@case("ai_move_avoiding_fire", count=60, poison=False, max_insns=800_000_000)
def ai_move_avoiding_fire(rng, shift):
    """the enemy a shooter (tank, super tank, boat or turret) most of the time, else one with no fire zone"""
    while True:
        pokes = _scene(rng, shift)
        enemy = rng.choice(_on_board(pokes, (TANK, SUPER_TANK, BOAT, TURRET)) or [1]) if rng.random() < 0.8 else rng.randrange(1, UNITS)
        unit, (col, row), (to_col, to_row) = _mover(rng, pokes, shift, enemy=enemy)
        _points(rng, pokes, shift, 0, 4)
        _finish(rng, shift, pokes)
        yield [UNIT_TABLE + unit * RECORD, UNIT_TABLE + enemy * RECORD, col, row, to_col, to_row], pokes


@case("ai_exec_board_astronef", count=30, poison=False, max_insns=800_000_000)
def ai_exec_board_astronef(rng, shift):
    while not shift:                              # _settle runs the host C on a scratch image: shift 0 only
        pokes = _scene(rng, shift)
        first = _mover(rng, pokes, shift, carried_too=False)
        astronef = 0x50 + rng.randint(1, 4)
        _set(pokes, astronef, OWNER, [_record(pokes, first[0], OWNER)])
        _plan(rng, pokes, astronef, first)
        _points(rng, pokes, shift, 0, 6)
        _settle(rng, shift, pokes, "ai_exec_board_astronef", [PLAN])
        yield [PLAN], pokes


@case("ai_exec_fire", count=30, poison=False, max_insns=800_000_000)
def ai_exec_fire(rng, shift):
    while not shift:                              # _settle runs the host C on a scratch image: shift 0 only
        pokes = _scene(rng, shift)
        pokes[FLASH_SPRITES + shift] = long(BANK)
        target = rng.choice(_on_board(pokes, MOVERS + (TURRET,)) or [1])
        first, second = _two_movers(rng, pokes, shift, enemy=target)
        _plan(rng, pokes, target, first, second, bonus=rng.choice((0, 0, 1, 2)))
        _points(rng, pokes, shift, 0, 14)
        _settle(rng, shift, pokes, "ai_exec_fire", [PLAN])
        yield [PLAN], pokes


@case("ai_exec_capture", count=20, poison=False, max_insns=800_000_000)
def ai_exec_capture(rng, shift):
    while not shift:                              # _settle runs the host C on a scratch image: shift 0 only
        pokes = _scene(rng, shift)
        if rng.random() < 0.3:                    # a sound still playing: the take-over waits it out first
            pokes[SAMPLE_PLAYING + shift] = word(1)
        first, second = _two_movers(rng, pokes, shift)
        _plan(rng, pokes, rng.randrange(1, UNITS), first, second, bonus=rng.choice((0, 0, 1, 2)))
        _points(rng, pokes, shift, 0, 14)
        _settle(rng, shift, pokes, "ai_exec_capture", [PLAN])
        yield [PLAN], pokes


@case("ai_exec_astronef_capture", count=16, poison=False, max_insns=800_000_000)
def ai_exec_astronef_capture(rng, shift):
    """batch 87's capture: the plan's unit is the astronef it names, the target a unit of the loser's slot"""
    while not shift:
        (astronef, new_owner, loser), pokes = capture_scene(rng, shift)
        _scene(rng, shift, pokes)
        unit = (astronef - UNIT_TABLE) // RECORD
        col, row = _record(pokes, unit, COL), _record(pokes, unit, ROW)
        target = rng.choice([u for u in range(1, UNITS) if pokes[UNIT_TABLE][u * RECORD + 1] == loser] or [unit])
        pokes[G["current_player"] + shift] = word(new_owner)
        _plan(rng, pokes, target, (unit, (col, row), _target(rng, pokes, shift, unit, (col, row))))
        _points(rng, pokes, shift, 6, 12)
        yield [PLAN], pokes
