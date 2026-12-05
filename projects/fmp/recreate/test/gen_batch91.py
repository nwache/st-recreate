"""Case generators for batch 91: run_ai_command, the computer's commands carried out, and ai_run_action, which builds
one from an action code and its operand words.

Each case is one command over batch 61's board scene (terrain, a realistic unit table, batch 60's sound state), the
screen swaps on batch 38's repeating tick (any number of them, one store): a move along a path of adjacent hexes
from the unit's own hex (animated whenever it has steps; a barge's from either of its hexes), an unload or a load
next to the carrier, a shot at an occupied hex, a take-over (its sound waited out: SAMPLE_PLAYING cleared at the
waits by schedule), a turret repair, a build, an astronef captured (batch 87's scene, its end of game included:
catalog `stop`) or a barge placed. The action points sit around the command's cost, so it is refused now and then.
An unused opcode (3, past 9) is refused outright. ai_run_action's operand words carry random high bytes (only the
low ones are taken); AI_ACT_MOVE's path pointers follow as longs.

The splice cases (shift != 0) leave out the take-over and the capture: their waits are the kit's scheduled stores,
which the spliced C's own spin loops never see.
"""
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch7 import neighbours_of
from gen_batch38 import _flip
from gen_batch61 import FLASH_SPRITES, _board
from gen_batch62 import _set
from gen_batch64 import _clear
from gen_batch87 import capture_scene
from gen_batch60 import SAMPLE_PLAYING
from gen_batch16 import BANK
from gen_batch70 import _IMAGE
import gen_batch71  # noqa: F401  (binds harness._lib.hexes_adjacent's signature)
import harness
from world import (ASTRONEF, ASTRONEF_UNITS, BARGE, BOARD_ROWS, BOAT, CARGO, CARRIED, COL, COL2, CRAB, FLAGS, FREE, G, HEXES,
                   LAYER, ORE_FIRST, OWNER, PONTOON as PONTOON_TYPE, PONTOON_MAP, RECORD, ROW, ROW2, SLOT, SUPER_TANK, TANK,
                   TRANSPORTER, TURRET, TYPE, UNIT_LIST_LEN, UNIT_LIST_STRIDE, UNIT_LISTS, UNIT_MAP, UNIT_TABLE, UNITS, long,
                   word)

MOVE, UNLOAD, LOAD, UNUSED, FIRE, TAKE_OVER, REPAIR, BUILD, CAPTURE, PLACE_BARGE, NONE = range(11)
COMMAND = 0x56000                                  # run_ai_command's command bytes
PATH_COLS, PATH_ROWS = 0x55000, 0x55010
HOLD_COUNTS, TURRETS_LEFT = 0x2aaa4, 0x2ab76
CAPTURE_SOUND_WAIT_PC, CAPTURE_DONE_WAIT_PC = 0x1fbb8, 0x1fc04


def _record(pokes, unit, field):
    return pokes[UNIT_TABLE][unit * RECORD + field]


def _hex(pokes, unit):
    return _record(pokes, unit, COL), _record(pokes, unit, ROW)


def _near(rng, pokes, unit):
    """a hex next to the unit's (or anywhere, now and then)"""
    col, row = _hex(pokes, unit)
    if rng.random() < 0.2 or col * BOARD_ROWS + row >= HEXES:
        return divmod(rng.randrange(HEXES), BOARD_ROWS)
    return divmod(rng.choice(neighbours_of(col, row)), BOARD_ROWS)


def _points(rng, cost):
    return rng.choice((cost - 1, cost, cost, cost + 3, rng.randrange(0, 16)))


def _on_board(pokes, kinds):
    """the world's units of those types standing on the board (on their hex in the unit map)"""
    return [u for u in range(1, UNITS) if _record(pokes, u, TYPE) in kinds and not _record(pokes, u, FLAGS) & CARRIED
            and _record(pokes, u, COL) * BOARD_ROWS + _record(pokes, u, ROW) < HEXES
            and pokes[UNIT_MAP][_record(pokes, u, COL) * BOARD_ROWS + _record(pokes, u, ROW)] == u]


def _move(rng, pokes):
    """a unit of the world's from its own hex (a barge's from either of its two); whether it animates (a barge's
    pivot -- one step next to its rear hex -- does not)"""
    barges = _on_board(pokes, (BARGE,))
    barge = bool(barges) and rng.random() < 0.3
    unit = rng.choice(barges if barge else _on_board(pokes, (TANK, SUPER_TANK, BOAT, CRAB, LAYER, PONTOON_TYPE)))
    first, rear = _hex(pokes, unit), (_record(pokes, unit, COL2), _record(pokes, unit, ROW2))
    if barge and rng.random() < 0.5:              # the path starts on the barge's second hex
        first, rear = rear, first
    steps = rng.choice((0, 1, 1, 2))
    path = [first]
    for _ in range(steps + 1):                    # a hex past the end too: the movers read only up to `steps`
        path.append(divmod(rng.choice(neighbours_of(*path[-1])), BOARD_ROWS))
    while barge and path[1] == rear:              # onto its own rear hex: both its hexes one, its facing -1 -- a sprite
        path[1] = divmod(rng.choice(neighbours_of(*first)), BOARD_ROWS)   # index past the bank, wild on the host
    if barge and steps == 1 and rng.random() < 0.5:   # the pivot: the path's second hex next to the rear one
        around = [divmod(hx, BOARD_ROWS) for hx in neighbours_of(*first) if hx in neighbours_of(*rear)]
        path[1] = rng.choice(around) if around else path[1]
    pivot = barge and steps == 1 and harness._lib.hexes_adjacent(_IMAGE, *path[1], *rear) & 0xffff
    before = divmod(rng.choice(neighbours_of(*first)), BOARD_ROWS)
    pokes.update({PATH_COLS - 1: bytes([before[0]] + [c for c, _ in path]) + bytes(4),
                  PATH_ROWS - 1: bytes([before[1]] + [r for _, r in path]) + bytes(4)})
    return [unit, steps], [PATH_COLS, PATH_ROWS], steps, steps > 0 and not pivot


def _lift(pokes, unit, carrier):
    """the unit off the board, aboard `carrier` (so a later redraw finds no stale cell of it)"""
    pokes[UNIT_MAP] = bytes(0 if cell == unit else cell for cell in pokes[UNIT_MAP])
    _set(pokes, unit, FLAGS, [CARRIED])
    _set(pokes, unit, TRANSPORTER, [0, carrier])


def _hold(rng, pokes, carrier, item):
    """item aboard the carrier: an astronef's hold list, any other carrier's cargo"""
    if carrier in ASTRONEF_UNITS:
        hold = UNIT_LISTS + _record(pokes, carrier, SLOT) * UNIT_LIST_STRIDE   # world()'s slot lists (1-4)
        if item < UNITS and hold in pokes:
            members = bytearray(pokes[hold])
            members[rng.randrange(UNIT_LIST_LEN)] = item
            pokes[hold] = bytes(members)
    else:
        cargo = list(pokes[UNIT_TABLE][carrier * RECORD + CARGO:carrier * RECORD + CARGO + 4])
        cargo[rng.randrange(4)] = item
        if item >= ORE_FIRST and rng.random() < 0.5:   # a smaller ore number in another slot: the first at or above
            cargo[rng.randrange(4)] = rng.randrange(ORE_FIRST, 0x100)
        _set(pokes, carrier, CARGO, cargo)


def _unload(rng, pokes):
    """an item aboard a carrier on the board put down next to it, the hex often empty and enterable (gen 64's)"""
    carriers = _on_board(pokes, (CRAB, BARGE, ASTRONEF))
    carrier = rng.choice(carriers) if carriers and rng.random() < 0.8 else rng.randrange(1, UNITS)
    item = rng.choice((rng.randrange(1, UNITS), rng.randrange(1, UNITS), rng.randrange(ORE_FIRST, 0x100), ORE_FIRST))
    if item < UNITS:
        _lift(pokes, item, carrier)
        if carrier + 1 < UNITS and rng.random() < 0.2:   # the record after the carrier's starts with the item's number:
            _set(pokes, carrier + 1, OWNER, [item])      # a cargo walk one slot too far would clear it
    _hold(rng, pokes, carrier, item)
    col, row = _near(rng, pokes, carrier)
    hx = col * BOARD_ROWS + row
    if rng.random() < 0.6:                        # an empty hex
        units = bytearray(pokes[UNIT_MAP])
        units[hx] = 0
        pokes[UNIT_MAP] = bytes(units)
    if rng.random() < 0.6:                        # enterable: the hex and the hexes around it (for a barge)
        _clear(pokes, [hx] + neighbours_of(col, row))
    return [carrier, item, col, row]


def _load(rng, pokes):
    pick = rng.random()
    transporter = rng.choice(ASTRONEF_UNITS) if pick < 0.14 else rng.randrange(1, UNITS)   # an astronef takes a barge
    col, row = _near(rng, pokes, transporter)
    hx = col * BOARD_ROWS + row
    units, pontoons = bytearray(pokes[UNIT_MAP]), bytearray(pokes[PONTOON_MAP])
    if pick < 0.2:                                # one of the barge numbers: both its hexes come off the unit map
        barge = rng.randrange(0x31, 0x35)
        units = bytearray(0 if cell == barge else cell for cell in units)
        col2, row2 = divmod(rng.choice(neighbours_of(col, row)), BOARD_ROWS)
        units[hx] = units[col2 * BOARD_ROWS + row2] = barge
        _set(pokes, barge, TYPE, [BARGE])
        _set(pokes, barge, FLAGS, [FREE])
        _set(pokes, barge, COL, [col, row, col2, row2])
    elif pick < 0.25:                             # the number just past the barges'
        units[hx] = 0x35
    elif pick < 0.35:
        units[hx] = rng.choice((ORE_FIRST, rng.randrange(ORE_FIRST, 0x100)))
    elif pick < 0.5:                              # nothing on the unit map: the pontoon map's
        units[hx] = 0
        pontoons[hx] = rng.randrange(0, UNITS)
    pokes[UNIT_MAP], pokes[PONTOON_MAP] = bytes(units), bytes(pontoons)
    if 0 < units[hx] < UNITS and rng.random() < 0.6:   # the transporter's player's unit, more often loadable
        _set(pokes, units[hx], OWNER, [_record(pokes, transporter, OWNER)])
    return [transporter, col, row]


def _fire(rng, shift, pokes):
    occupied = [hx for hx in range(HEXES) if 0 < pokes[UNIT_MAP][hx] < UNITS]
    col, row = divmod(rng.choice(occupied), BOARD_ROWS)
    if rng.random() < 0.2:                        # a pontoon there: the shot takes it first
        pontoons = bytearray(pokes[PONTOON_MAP])
        pontoons[col * BOARD_ROWS + row] = rng.randrange(1, UNITS)
        pokes[PONTOON_MAP] = bytes(pontoons)
    pokes[FLASH_SPRITES + shift] = long(BANK)
    return [col, row, rng.randrange(1, UNITS), rng.randrange(1, UNITS)]


def _take_over(rng, pokes, schedule):
    if rng.random() < 0.3:                        # a sound still playing: waited out first
        pokes[SAMPLE_PLAYING] = word(1)          # host only: no shift
        schedule.append({"pc": CAPTURE_SOUND_WAIT_PC, "nth": 1 + rng.choice((0, 1, 3)), "addr": SAMPLE_PLAYING, "width": 2,
                         "value": 0})
    schedule.append({"pc": CAPTURE_DONE_WAIT_PC, "nth": 1 + rng.choice((0, 1, 3)), "addr": SAMPLE_PLAYING, "width": 2, "value": 0})
    return [rng.randrange(1, UNITS), rng.randint(1, 4), rng.randint(1, 4)]


def _repair(rng, shift, pokes):
    turret = rng.randrange(1, UNITS)
    _set(pokes, turret, TYPE, [TURRET])
    _set(pokes, turret, FLAGS, [rng.choice((0x10, 0x20, 0x30))])
    pokes[TURRETS_LEFT + shift] = b"".join(word(rng.randrange(0, 4)) for _ in range(5))
    return [turret]


def _build(rng, pokes):
    builder = rng.randrange(1, UNITS)
    col, row = _near(rng, pokes, builder)
    return [builder, col, row, rng.randint(1, 9)]


def _place_barge(rng, pokes):
    carrier = rng.choice((rng.randrange(1, UNITS), rng.choice(ASTRONEF_UNITS)))
    barge = rng.randrange(0x31, 0x35)
    _set(pokes, barge, TYPE, [BARGE])
    _lift(pokes, barge, carrier)
    col, row = _near(rng, pokes, carrier)
    col2, row2 = divmod(rng.choice(neighbours_of(col, row)), BOARD_ROWS)
    return [carrier, barge, col, row, col2, row2]


def _command(rng, shift):
    """(opcode, operand bytes, the move's path pointers, pokes, finish, animated) for one command. finish(swaps)
    declares its scheduled stores, and the screen swaps' repeating tick when `swaps`; a store or tick the run never
    uses is refused, so a command the points do not cover schedules nothing"""
    splice = bool(shift)
    opcode = rng.choice((MOVE, MOVE, MOVE, UNLOAD, UNLOAD, LOAD, LOAD, FIRE, FIRE, REPAIR, BUILD, PLACE_BARGE, UNUSED, NONE)
                        + (() if splice else (TAKE_OVER, TAKE_OVER, CAPTURE, CAPTURE)))
    cost = 2 if opcode in (FIRE, REPAIR) else 1
    points = _points(rng, cost)
    if opcode == CAPTURE:
        (astronef, new_owner, loser), pokes = capture_scene(rng, shift)
        pokes[G["action_points"]] = word(points & 0xffff)
        if points > 0:                            # carried out: capture_scene's own tick and end-of-game script
            return opcode, [(astronef - UNIT_TABLE) // RECORD, new_owner, loser], [], pokes, lambda swaps: None, False
        for key in (SCHEDULE, WAIT_SITES):        # refused before anything runs
            del pokes[key]
        schedule = []
        operands, pointers, animated = [(astronef - UNIT_TABLE) // RECORD, new_owner, loser], [], False
    else:
        pokes = _board(rng, shift)
        schedule, pointers, animated = [], [], opcode == FIRE
    if opcode == MOVE:
        operands, pointers, cost, animated = _move(rng, pokes)
        points = _points(rng, cost)
    elif opcode == UNLOAD:
        operands = _unload(rng, pokes)
    elif opcode == LOAD:
        operands = _load(rng, pokes)
    elif opcode == FIRE:
        operands = _fire(rng, shift, pokes)
    elif opcode == TAKE_OVER:
        operands = _take_over(rng, pokes, schedule if points >= cost else [])
    elif opcode == REPAIR:
        operands = _repair(rng, shift, pokes)
    elif opcode == BUILD:
        operands = _build(rng, pokes)
    elif opcode == PLACE_BARGE:
        operands = _place_barge(rng, pokes)
    elif opcode != CAPTURE:
        operands = [rng.randrange(256) for _ in range(6)]
        opcode = UNUSED if opcode == UNUSED else rng.choice((NONE, 11, 0x80, 0xff))
    pokes[HOLD_COUNTS + shift] = b"".join(word(rng.randrange(0, 10)) for _ in range(5))
    pokes[G["action_points"] + shift] = word(points & 0xffff)

    def finish(swaps):
        if swaps:
            _flip(rng, shift, pokes, ticking=True, schedule=schedule)
        elif schedule:
            pokes[SCHEDULE] = schedule
        if schedule:                              # both sound waits polled, a store due at one or both
            pokes[WAIT_SITES] = sorted(set(pokes.get(WAIT_SITES, ())) | {CAPTURE_SOUND_WAIT_PC, CAPTURE_DONE_WAIT_PC})
    return opcode, operands, pointers, pokes, finish, animated and points >= cost


@case("run_ai_command", count=120, poison=False, max_insns=800_000_000)
def run_ai_command(rng, shift):
    while True:
        opcode, operands, pointers, pokes, finish, animated = _command(rng, shift)
        finish(animated)
        trailing = bytes(rng.randrange(1, UNITS) for _ in range(4))   # a unit number past the operands: read one too many, it shows
        pokes[COMMAND] = bytes([opcode & 0xff] + operands) + b"".join(long(p) for p in pointers) + trailing
        yield [COMMAND], pokes


@case("ai_run_action", count=120, poison=False, max_insns=800_000_000)
def ai_run_action(rng, shift):
    while True:
        opcode, operands, pointers, pokes, finish, _ = _command(rng, shift)
        if opcode in (REPAIR, UNUSED) and rng.random() < 0.5:
            opcode = rng.choice((UNUSED, REPAIR, -1, 0x8000))   # no operand count: refused as AI_ACT_NONE
        words = [rng.randrange(256) << 8 | value for value in operands]
        for pointer in pointers:
            words += [pointer >> 16, pointer & 0xffff]
        finish(True)                              # redraw_board swaps (a capture carried out brings its own tick)
        yield [opcode, words], pokes
