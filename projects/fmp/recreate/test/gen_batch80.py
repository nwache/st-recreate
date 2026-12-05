"""Case generators for batch 80: human_deploy, a human player's deployment, scripted as the kit's scheduled writes.

Each case is a short session over batch 39's board scene with batch 60's sound state. Every poll of
poll_select_input (the first is the opening wait for a release) may carry a store: idle passes, a right click on
a hold-list entry (its unit taken out), its release, then one of three -- the mouse moved onto an empty entry and
a right click (the unit built back), onto the board and a right click (set down: deploy_drop, pick_up_at), or a
left click off the panel (a barge rotated) -- and the turn timer's event, which ends the loop at that pass. Now and
then Ctrl toggles the free mode (its release scheduled at the toggle's own wait), or a scroll key is held. The screen
swaps go through the kit's repeating tick (_flip(ticking=True)), so a session's length costs no stores. Mouse moves
are stores to MOUSE_X / MOUSE_Y's low bytes a poll ahead, since a pass reads the mouse before it polls. Host only.
"""
import ctypes

import harness
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch23 import _scene
from gen_batch33 import VIEW_ROW
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch40 import MAX_COL, MAX_ROW
from gen_batch60 import _state as _sound
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from gen_batch62 import _set
from gen_batch65 import _one_ore
from world import (ASTRONEF, BARGE, BOARD_COLS, BOARD_ROWS, BOAT, CARGO, CRAB, TANK, FACING, G, HEX_FLAGS, PONTOON, PONTOON_MAP, RECORD,
                   TYPE, UNIT_LISTS, UNIT_MAP, UNIT_TABLE, word)

MOUSE_X, MOUSE_Y = 0x2a1ac, 0x2a1ae
BOARD_SCROLL_X, BOARD_SCROLL_Y = 0x2ab52, 0x2ab50
TIMER_EVENT = 0x2ae34
CTRL, SCROLL_UP_KEY = 0x1d, 0x11
CTRL_UP_WAIT_PC = 0x17384
ENTRY_PIXELS, ENTRY_Y = 32, 40                    # ASTRONEF_VIEW_LAYOUT's hold entries 0-3: 32 px wide, rows 32-63
BOARD_X, BOARD_Y = 200, 150                       # off the panel (it sits at the screen's corner): a board hex
EDGE_X, EDGE_SCROLL_DELAY = 0, 0x29060            # the mouse at the left edge, the edge's poll count already past its wait
UNIT_LIST_STRIDE = 0x50
LANDING_ZONE_MAP = 0x71400                        # world.py's landing-zone map
HEAVY_CARGO_UNIT = 2
SUPER_TANK_ONLY_BIT = 0x4                         # in the super tank's barred bits (6), not the crab's (2)
SCROLL_DOWN_X, BUTTON_Y = 50, 10                  # ASTRONEF_VIEW_LAYOUT's button 5 (scroll down): x 42-60, rows 0-31
DRAWN_CASES = 120

# ---- the pinned cases (STATUS, "Mutation rerun, 2026-12-04"): appended after the drawn ones, which hash the same
PINS = ("edge_bottom", "build_back", "boat_inland", "barge_blocked", "look")
PIN_CASES = 4
EDGE_BOTTOM_Y, EDGE_MID_X = 199, 150              # the mouse at the bottom edge (y past EDGE_BOTTOM), clear of the sides
INPUT_BUTTONS_WAIT_PC, INPUT_KEY_WAIT_PC = 0x1954a, 0x19550   # input_released_polled's two reads
LOOK_KEY, RETURN, STRAY_KEY = 0x01, 0x1c, 0x1e    # Esc: the look button; look_at_board ends with 1 on Return
HEX_OCCUPIED = 0x08                               # hex flags: a unit there, which a barge's check refuses
PIN_INSNS = 600_000_000

harness._lib.hex_at_screen.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_int16, ctypes.c_int16, ctypes.c_int16,
                                       ctypes.POINTER(ctypes.c_int16), ctypes.POINTER(ctypes.c_int16)]


def _board_hex(pokes, origin):
    """the hex the board click lands on, from the C on the case's image"""
    scratch = harness.candidate_image(harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)}))
    col, row = ctypes.c_int16(), ctypes.c_int16()
    harness._lib.hex_at_screen(scratch, BOARD_X, BOARD_Y, origin, ctypes.byref(col), ctypes.byref(row))
    return col.value, row.value


def _open_ground(rng, pokes, col, row, player):
    """the hex and the hexes around it empty, clear and the player's zone, so a set-down can succeed"""
    flags, units, zones = bytearray(pokes[HEX_FLAGS]), bytearray(pokes[UNIT_MAP]), bytearray(pokes[LANDING_ZONE_MAP])
    for c in range(col - 1, col + 2):
        for r in range(row - 1, row + 2):
            if 0 <= c < BOARD_COLS and 0 <= r < BOARD_ROWS:
                hx = c * BOARD_ROWS + r
                flags[2 * hx:2 * hx + 2], units[hx], zones[hx] = word(0), 0, player
    if rng.random() < 0.3:                        # the target flagged 0x4 alone: a heavy crab's mask bars it, a crab's not
        hx = col * BOARD_ROWS + row
        flags[2 * hx:2 * hx + 2] = word(SUPER_TANK_ONLY_BIT)
    pokes.update({HEX_FLAGS: bytes(flags), UNIT_MAP: bytes(units), LANDING_ZONE_MAP: bytes(zones)})


def _poke(shift, nth, addr, value, width=1, pc=SELECT_POLL_PC):
    return {"pc": pc + shift, "nth": nth, "addr": addr + shift, "width": width, "value": value}


def _setup(rng, shift):
    """a case's scene: (pokes, player, entry, unit) -- the board, the sound state, the view, the hold list's entry the
    mouse is on and its unit (made one of the types deploy_drop treats apart now and then), open ground under the board
    click, now and then the mouse at the left edge"""
    _, pokes = _scene(rng, shift)
    _board(rng, shift, pokes)
    pokes.update(_sound(rng, shift))
    players = int.from_bytes(pokes[G["num_players"] + shift], "big")
    player = rng.randint(1, players)
    entry = rng.randrange(4)
    pokes.update({VIEW_ROW + shift: word(rng.randrange(0, MAX_ROW + 1)) + word(rng.randrange(0, MAX_COL + 1)),
                  BOARD_SCROLL_X + shift: word(0), BOARD_SCROLL_Y + shift: word(0),
                  MOUSE_X + shift: word(entry * ENTRY_PIXELS + 5) + word(ENTRY_Y),
                  MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0", TIMER_EVENT + shift: word(0)})
    listed = pokes[UNIT_LISTS + player * UNIT_LIST_STRIDE]
    for member in listed:                         # world.py may make units 1 / 84 astronefs: the panel's sprite for
        if member and pokes[UNIT_TABLE][member * RECORD + TYPE] == ASTRONEF:   # one runs past the test bank
            _set(pokes, member, TYPE, [TANK])
    unit = listed[entry]
    if unit:                                      # at most one ore aboard: built back into the hold at the end, each
        _one_ore(pokes, unit)                     # ore plays sfx_01, and a second waits for the first (no IRQ here)
    if unit and rng.random() < 0.7:               # the entry's unit one of the types deploy_drop treats apart
        kind_of = rng.choice((BARGE, BOAT, PONTOON, CRAB, CRAB))
        _set(pokes, unit, TYPE, [kind_of])
        _set(pokes, unit, FACING, [rng.randrange(6)])
        if kind_of == CRAB:                       # unit 2 aboard (the heavy mask): a tank, a type a crab carries, so
            _set(pokes, unit, CARGO, rng.choice(([HEAVY_CARGO_UNIT, 0], [0, HEAVY_CARGO_UNIT], [0, 0])))   # its icon is drawable
            _set(pokes, HEAVY_CARGO_UNIT, TYPE, [TANK])
    if rng.random() < 0.7:
        col, row = _board_hex(pokes, int.from_bytes(pokes[VIEW_ROW + shift][2:4], "big"))
        if 0 <= col < BOARD_COLS and 0 <= row < BOARD_ROWS:
            _open_ground(rng, pokes, col, row, player)
    if rng.random() < 0.15:                       # the mouse at the left edge: edge_scroll moves the view
        pokes.update({MOUSE_X + shift: word(EDGE_X) + word(ENTRY_Y + 60), EDGE_SCROLL_DELAY + shift: word(9)})
    return pokes, player, entry, unit


@case("human_deploy", count=DRAWN_CASES + PIN_CASES * len(PINS), poison=False, max_insns=600_000_000)
def human_deploy(rng, shift):
    for _ in range(DRAWN_CASES):
        pokes, player, entry, unit = _setup(rng, shift)
        stores, poll = [], 1 + rng.choice((1, 2))    # poll 1: the opening release wait; then the passes, idle a while
        kind = rng.choice(("idle", "pick", "pick", "pick", "ctrl", "scroll", "scroll"))
        if kind == "ctrl":
            stores += [_poke(shift, poll, LAST_KEY, CTRL), _poke(shift, 1 + rng.choice((0, 2)), LAST_KEY, 0, pc=CTRL_UP_WAIT_PC)]
            poll += 1
            kind = rng.choice(("idle", "pick", "pick"))
        elif kind == "scroll":
            stores.append(_poke(shift, poll, LAST_KEY, SCROLL_UP_KEY))
            poll += 1 + 1                              # its pass, then the release wait's one poll
            if rng.random() < 0.6:                     # the key let go, the mouse on button 5 and a right click (scroll down)
                stores += [_poke(shift, poll - 1, LAST_KEY, 0), _poke(shift, poll - 1, MOUSE_X + 1, SCROLL_DOWN_X),
                           _poke(shift, poll - 1, MOUSE_Y + 1, BUTTON_Y), _poke(shift, poll, MOUSE_BUTTONS, 2),
                           _poke(shift, poll + 1, MOUSE_BUTTONS, 0)]
                poll += 2
        if kind == "pick":
            stores.append(_poke(shift, poll, MOUSE_BUTTONS, 2))                # the right click on the entry
            stores.append(_poke(shift, poll + 1, MOUSE_BUTTONS, 0))            # ...released at the next poll
            then = rng.choice(("back", "board", "board", "rotate", "load", "none"))
            if then == "board" and unit and pokes[UNIT_TABLE][unit * RECORD + TYPE] == PONTOON:
                then = "back"                         # a pontoon set down falls on to a second drop and a second sound,
                                                      # which waits for the first's end (no IRQ ends it here)
            if then != "none":
                if then in ("back", "load"):          # another entry: a right click puts the unit back if it is empty,
                    stores.append(_poke(shift, poll + 1, MOUSE_X + 1, ((entry + 1) % 4) * ENTRY_PIXELS + 5))   # a left
                    if then == "load":                # click loads its unit into the carried one
                        then = "rotate"
                else:
                    stores += [_poke(shift, poll + 1, MOUSE_X + 1, BOARD_X), _poke(shift, poll + 1, MOUSE_Y + 1, BOARD_Y)]
                stores.append(_poke(shift, poll + 2, MOUSE_BUTTONS, 1 if then == "rotate" else 2))
                stores.append(_poke(shift, poll + 3, MOUSE_BUTTONS, 0))
                poll += 2
            poll += 2
        stores.append(_poke(shift, poll + rng.choice((0, 1)), TIMER_EVENT, 1, width=2))   # the turn timer ends it
        _flip(rng, shift, pokes, ticking=True, schedule=stores)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {SELECT_POLL_PC + shift, CTRL_UP_WAIT_PC + shift})
        yield [player, player], pokes
    for kind in PINS:
        made = 0
        for _ in range(200):
            if made == PIN_CASES:
                break
            pinned = _pin(rng, shift, kind)
            if pinned is not None:
                made += 1
                yield pinned


def _neighbours(col, row):
    from gen_batch7 import neighbours_of
    return neighbours_of(col, row)


def _finishes(pokes, args):
    """the original's run of a pinned case reaches the timer's event (a script it does not finish is drawn again)"""
    from recreate_kit import project
    from recreate_kit.batch.cases import SCHEDULE, split_schedule, stack_bytes
    import catalog
    import emu
    function = catalog.BY_NAME["human_deploy"]
    image, schedule = split_schedule(pokes)
    image = {k: v for k, v in image.items() if isinstance(k, int)}
    image[emu.STACK_TOP + 4] = stack_bytes(function, args)
    try:
        emu.run(harness.make_image(image), function.entry, dict(project.current().batch.entry_regs), max_insns=PIN_INSNS,
                **{k: v for k, v in schedule.items() if k != SCHEDULE}, schedule=schedule.get(SCHEDULE))
    except RuntimeError:
        return False
    return True


def _pin(rng, shift, kind):
    """a pinned case ([player, player], pokes), or None when the scene cannot stage it or the original does not finish"""
    pokes, player, entry, unit = _setup(rng, shift)
    stores, poll, sites = [], 1 + rng.choice((1, 2)), {SELECT_POLL_PC + shift}
    listed = bytearray(pokes[UNIT_LISTS + player * UNIT_LIST_STRIDE])
    origin = int.from_bytes(pokes[VIEW_ROW + shift][2:4], "big")

    def click(at_poll, x=None, y=None, button=2):
        if x is not None:
            stores.extend([_poke(shift, at_poll - 1, MOUSE_X + 1, x), _poke(shift, at_poll - 1, MOUSE_Y + 1, y)])
        stores.extend([_poke(shift, at_poll, MOUSE_BUTTONS, button), _poke(shift, at_poll + 1, MOUSE_BUTTONS, 0)])

    if kind == "edge_bottom":                     # the mouse held at the bottom edge past edge_scroll's wait
        if origin >= MAX_COL:
            return None
        pokes.update({MOUSE_X + shift: word(EDGE_MID_X) + word(EDGE_BOTTOM_Y), EDGE_SCROLL_DELAY + shift: word(9)})
        poll += rng.choice((2, 4, 6))
    elif kind in ("build_back", "boat_inland", "barge_blocked"):
        if not unit:
            return None
        if kind == "build_back":                  # the unit taken out, then built back into an empty entry
            other = (entry + 1) % 4
            listed[other] = 0
            pokes[UNIT_LISTS + player * UNIT_LIST_STRIDE] = bytes(listed)
            click(poll)
            click(poll + 2, other * ENTRY_PIXELS + 5, ENTRY_Y)
        else:                                     # set down on the board: a boat inland, a barge where a check fails
            col, row = _board_hex(pokes, origin)
            if not (1 <= col < BOARD_COLS - 1 and 1 <= row < BOARD_ROWS - 1):
                return None
            _set(pokes, unit, TYPE, [BOAT if kind == "boat_inland" else BARGE])
            _set(pokes, unit, FACING, [rng.randrange(6)])
            _open_ground(rng, pokes, col, row, player)
            if kind == "barge_blocked":           # one of the six checks fails: on the hex or on all its neighbours
                hexes = [col * BOARD_ROWS + row] if rng.random() < 0.5 else _neighbours(col, row)
                block = rng.choice(("flags", "pontoon", "unit"))
                maps = {"flags": bytearray(pokes[HEX_FLAGS]), "pontoon": bytearray(pokes[PONTOON_MAP]), "unit": bytearray(pokes[UNIT_MAP])}
                for hx in hexes:
                    if block == "flags":
                        maps["flags"][2 * hx:2 * hx + 2] = word(HEX_OCCUPIED)
                    else:
                        maps[block][hx] = rng.randrange(1, 0x50)
                pokes.update({HEX_FLAGS: bytes(maps["flags"]), PONTOON_MAP: bytes(maps["pontoon"]), UNIT_MAP: bytes(maps["unit"])})
            click(poll)
            click(poll + 2, BOARD_X, BOARD_Y)
        poll += 4
    elif kind == "look":                          # Esc: the look button; Return ends the look with 1 (the turn's end)
        stores.append(_poke(shift, poll, LAST_KEY, LOOK_KEY))
        stores.append(_poke(shift, 1, LAST_KEY, 0, pc=INPUT_KEY_WAIT_PC))
        sites |= {INPUT_BUTTONS_WAIT_PC + shift, INPUT_KEY_WAIT_PC + shift}
        poll += rng.choice((2, 3))
        ends = rng.choice((RETURN, RETURN, STRAY_KEY))
        stores.extend([_poke(shift, poll, LAST_KEY, ends), _poke(shift, poll + 2, LAST_KEY, 0)])
        poll += 3
    stores.append(_poke(shift, poll + rng.choice((0, 1)), TIMER_EVENT, 1, width=2))
    _flip(rng, shift, pokes, ticking=True, schedule=stores)
    pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | sites)
    return ([player, player], pokes) if _finishes(pokes, [player, player]) else None
