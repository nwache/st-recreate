"""Case generators for batch 93: the AI's single steps -- a tank stepping aside off a mountain next to another of
the player's mountain tanks (ai_step_aside, ai_split_mountain_tanks), the astronefs loading the ore around them
(ai_astronefs_load_ore), stranded units walking out of another player's zone (ai_free_stranded).

Batch 92's scene: batch 61's board, the hex flags the tide makes of it, the path maps; the swaps on the repeating
tick. Pairs of the current player's tanks are put on adjacent mountain hexes (the tide's flags say which), ore on
the hexes around its astronefs, its units flagged stuck on hexes marked with another player's zone bit. Each step
is one AI_ACT_MOVE, animated with its sound: where a run makes several, batch 92's _settle finds the sound waits
the missing sample IRQ leaves spinning and schedules their clears (those three are host only).
"""
import copy

from recreate_kit.batch.cases import case
from gen_batch33 import MAP, TERRAIN_TILES, _tile_bank
from gen_batch38 import _flip
from gen_batch7 import neighbours_of
from gen_batch62 import _set
from gen_batch91 import _on_board, _record
from gen_batch92 import MOVERS, _retide, _scene, _scratch, _settle
import oracle_call
from recreate_kit.batch import cases
from world import (ASTRONEF, ASTRONEF_UNITS, BOARD_ROWS, COL, FLAGS, G, HEX_FLAGS, HEXES, ORE_FIRST, OWNER, RECORD, ROW, STUCK,
                   TANK, TURRET, TYPE, UNIT_MAP, UNIT_TABLE, word)

MOUNTAIN = 0x04
OTHER_PLAYERS_BITS = 0x2ae04
MOUNTAIN_TILES, MAX_TILE = (9, 11, 23), 23              # terrain_class 2: TIDE_TERRAIN_FLAGS gives HEX_MOUNTAIN (hex_flags low byte)
RING, RING_BYTES = 0xa0000, 80                     # _ring's scratch output


def _player(pokes, shift):
    return int.from_bytes(pokes[G["current_player"] + shift], "big")


def _flag_low(pokes, hx):
    return pokes[HEX_FLAGS][2 * hx + 1]


def _place(pokes, shift, unit, hx):
    """the unit moved onto hex hx (off its own), the tide redone"""
    col, row = _record(pokes, unit, COL), _record(pokes, unit, 7)
    units = bytearray(pokes[UNIT_MAP])
    if col * BOARD_ROWS + row < HEXES and units[col * BOARD_ROWS + row] == unit:
        units[col * BOARD_ROWS + row] = 0
    units[hx] = unit
    pokes[UNIT_MAP] = bytes(units)
    _set(pokes, unit, COL, list(divmod(hx, BOARD_ROWS)))
    _set(pokes, unit, FLAGS, [0])
    _retide(pokes, shift)


def _mountains(rng, pokes, shift):
    """mountain clusters on the terrain map (tile values whose terrain class the tide flags HEX_MOUNTAIN; batch 33's
    random map, values 0-7, has none), the tile bank widened so the board draws them, and the tide redone"""
    terrain = bytearray(pokes[MAP])
    for _ in range(rng.randint(3, 6)):
        hx = rng.randrange(HEXES)
        for at in [hx] + neighbours_of(*divmod(hx, BOARD_ROWS)):
            if rng.random() < 0.7:
                terrain[at] = rng.choice(MOUNTAIN_TILES)
    pokes[MAP] = bytes(terrain)
    pokes[TERRAIN_TILES] = _tile_bank(rng, MAX_TILE + 1, 2)
    _retide(pokes, shift)


def _mountain_pairs(rng, pokes, shift, pairs):
    """up to `pairs` of the current player's tanks on adjacent mountain hexes, on mountains seeded first; the tanks
    placed returned"""
    _mountains(rng, pokes, shift)
    player = _player(pokes, shift)
    mountains = [hx for hx in range(HEXES) if _flag_low(pokes, hx) & MOUNTAIN]
    rng.shuffle(mountains)
    placed = []
    for hx in mountains:
        if len(placed) >= 2 * pairs:
            break
        partner = [nb for nb in neighbours_of(*divmod(hx, BOARD_ROWS)) if nb in mountains and not pokes[UNIT_MAP][nb]]
        if pokes[UNIT_MAP][hx] or not partner:
            continue
        for at in (hx, rng.choice(partner)):
            tank = rng.choice([u for u in range(1, 0x51) if u not in placed and _record(pokes, u, TYPE) not in (4, 9)])
            _set(pokes, tank, TYPE, [TANK])
            _set(pokes, tank, OWNER, [player])
            _place(pokes, shift, tank, at)
            placed.append(tank)
    return placed


def _box_in(rng, pokes, shift, unit):
    """every free neighbour of the unit's hex taken by another of the world's movers (none from those neighbours):
    no step is open, ai_step_aside's 0"""
    around = neighbours_of(_record(pokes, unit, COL), _record(pokes, unit, ROW))
    spare = [u for u in _on_board(pokes, MOVERS) if u != unit and _record(pokes, u, COL) * BOARD_ROWS + _record(pokes, u, ROW) not in around]
    rng.shuffle(spare)
    for hx in around:
        if not pokes[UNIT_MAP][hx] and spare:
            _place(pokes, shift, spare.pop(), hx)


STEP_INSNS = 800_000_000


@case("ai_step_aside", count=40, poison=False, max_insns=STEP_INSNS)
def ai_step_aside(rng, shift):
    """a tank of a mountain pair (or any unit of the world's), its neighbours as the board has them. Shift 0 only: the
    original's run at the Ghidra addresses decides the tick (test_splice runs the cases there)"""
    while not shift:
        pokes = _scene(rng, shift)
        placed = _mountain_pairs(rng, pokes, shift, rng.choice((1, 2)))
        unit = rng.choice(placed) if placed and rng.random() < 0.7 else rng.choice(_on_board(pokes, MOVERS) or [1])
        if rng.random() < 0.25:                    # boxed in: the no-step return
            _box_in(rng, pokes, shift, unit)
        yield [UNIT_TABLE + unit * RECORD], _with_tick_if_it_steps(rng, shift, pokes, unit)


def _with_tick_if_it_steps(rng, shift, pokes, unit):
    """the case with the swaps' tick when the unit steps (a step redraws the board, the only swap), without it when not:
    a tick the run never uses is refused, and so is a swap with no tick. The original's run with the tick decides --
    it ends cleanly when the unit stepped, and is refused for a tick that never came due when it did not"""
    ticked = _flip(rng, shift, copy.deepcopy(pokes), ticking=True)
    image, schedule = cases.split_schedule(ticked)
    try:
        oracle_call.run("ai_step_aside", (UNIT_TABLE + unit * RECORD,), pokes=image, max_insns=STEP_INSNS, **schedule)
    except RuntimeError as refusal:
        if not oracle_call.only_unused_stores(refusal):
            raise
        return pokes
    return ticked


@case("ai_split_mountain_tanks", count=16, poison=False, max_insns=800_000_000)
def ai_split_mountain_tanks(rng, shift):
    while not shift:
        pokes = _scene(rng, shift)
        _mountain_pairs(rng, pokes, shift, rng.choice((0, 1, 2)))
        pokes[G["action_points"] + shift] = word(rng.choice((0, 1, 2, 3, 6)))
        _settle(rng, shift, pokes, "ai_split_mountain_tanks", [])
        yield [], pokes


def _ring(pokes, shift, astronef):
    """the hexes around the astronef, as unit_neighbour_hexes (all) lists them for ai_astronefs_load_ore"""
    scratch = _scratch(pokes, shift)
    oracle_call.into(scratch, "unit_neighbour_hexes", (UNIT_TABLE + astronef * RECORD, RING, 1))
    hexes = []
    for at in range(RING, RING + RING_BYTES, 4):
        col = int.from_bytes(bytes(scratch[at:at + 2]), "big", signed=True)
        if col < 0:
            break
        hexes.append(col * BOARD_ROWS + int.from_bytes(bytes(scratch[at + 2:at + 4]), "big"))
    return hexes


@case("ai_astronefs_load_ore", count=16, poison=False, max_insns=800_000_000)
def ai_astronefs_load_ore(rng, shift):
    """ore (now and then $F0 itself) on a few of the hexes around the current player's astronef(s)"""
    while not shift:
        pokes = _scene(rng, shift)
        player = _player(pokes, shift)
        density = rng.choice((0, 0.3, 0.3))           # now and then no ore at all: nothing loaded, points left
        for astronef in ASTRONEF_UNITS:
            if _record(pokes, astronef, OWNER) != player and rng.random() < 0.8:
                continue
            _set(pokes, astronef, OWNER, [player])
            units = bytearray(pokes[UNIT_MAP])
            for hx in _ring(pokes, shift, astronef):
                if not 0 <= hx < HEXES:
                    continue
                if not density and units[hx] >= ORE_FIRST:   # none at all (world()'s own ore cleared too)
                    units[hx] = 0
                elif rng.random() < density:
                    units[hx] = rng.choice((ORE_FIRST, rng.randrange(ORE_FIRST, 0x100)))
            pokes[UNIT_MAP] = bytes(units)
        _retide(pokes, shift)
        pokes[G["action_points"] + shift] = word(rng.choice((0, 1, 2, 3, 6)))
        _settle(rng, shift, pokes, "ai_astronefs_load_ore", [])
        yield [], pokes


@case("ai_free_stranded", count=16, poison=False, max_insns=800_000_000)
def ai_free_stranded(rng, shift):
    """a few of the current player's units stuck on hexes marked with another player's zone bit. The first step's
    tide rebuilds the flags without those marks (the tide's zones are fire coverage, which would cover the neighbours
    too and leave nowhere to step), so a case frees one unit at most"""
    while not shift:
        pokes = _scene(rng, shift)
        player = _player(pokes, shift)
        others = int.from_bytes(bytes(_scratch(pokes, shift)[OTHER_PLAYERS_BITS + 2 * player:][:2]), "big")
        zone_bits = [1 << bit for bit in range(16) if others >> bit & 1] or [0x10]
        flags = bytearray(pokes[HEX_FLAGS])
        for unit in rng.sample(_on_board(pokes, MOVERS) or [1], 3):
            _set(pokes, unit, OWNER, [player if rng.random() < 0.8 else player % 4 + 1])   # now and then another's
            _set(pokes, unit, FLAGS, [STUCK])
            if rng.random() < 0.15:                   # a stuck turret or astronef: never one to walk free
                _set(pokes, unit, TYPE, [rng.choice((TURRET, ASTRONEF))])
            hx = _record(pokes, unit, COL) * BOARD_ROWS + _record(pokes, unit, 7)
            if rng.random() < 0.8:
                flags[2 * hx:2 * hx + 2] = word(int.from_bytes(flags[2 * hx:2 * hx + 2], "big") | rng.choice(zone_bits))
        pokes[HEX_FLAGS] = bytes(flags)
        pokes[G["action_points"] + shift] = word(rng.choice((0, 1, 2, 3, 6)))
        _settle(rng, shift, pokes, "ai_free_stranded", [])
        yield [], pokes
