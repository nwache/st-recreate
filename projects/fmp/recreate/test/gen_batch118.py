"""Case generators for batch 118: human_turn_loop, a human player's turn on the board, scripted as the kit's scheduled
stores.

Batch 92's move scene (batch 61's board, the path maps, the tide's hex flags), the status panel's button table laid out
at the panel as game_main lays it out, the turn's points. A case is a short session: a few stories, each a key and the
clicks that follow it -- a unit picked and a path drawn hex by hex then carried out (a right click steps it, a left
click animates it), a unit's information panel, a transporter's panel, a shooter / target / second shooter, a capture,
a turret rebuilt, a mountain step, a stuck unit freed, a take-off on the last turn, the panel's buttons, the
turn-wide hotkeys -- then the turn timer's event (TIMER_EVENT 1, or 2 the time-out and its sound), which ends the loop
at that pass.

Every input is a store at poll_select_input's site. A pass polls it twice when nothing else does (the click's poll,
then the left button's), so an input HELD FOR TWO POLLS is seen by exactly one of each: a key by one pass's key
switch, a right click by one click poll, a left click by one left-button poll, whichever poll it starts at. A key with
a release wait of its own (the original re-reads LAST_KEY at a site) also gets its release there, at that site's next
arrival. The pointer moves a poll ahead of a press: a pass reads it before it polls. Where the stores land beyond that
the original's own run of the case finds out (not the C's: under mutate.py the C is the mutant, which would drop the
scripts that tell it apart), a script whose run is refused (a wait the script never releases) is drawn again, and the
wait sites the run reached are the case's. Then PIN_CASES of each pinned story (PINS): the paths the drawn stories
rarely reach (STATUS, "Gap pins, 2026-12-04"). The screen swaps
tick through the kit's repeating store, and every sound wait gets a repeating SAMPLE_PLAYING clear (batch 97's): each
ends at its first poll. Host only.
"""
import ctypes
from itertools import count

import harness
import catalog
import emu  # noqa: E402  (on the path once harness is imported)
from recreate_kit import project
from recreate_kit.batch import cases
from recreate_kit.batch.cases import HW_SEED, SCHEDULE, WAIT_SITES, case
from gen_batch38 import SELECT_POLL_PC, SWAP_VBL_WAIT_PC, _flip
from gen_batch60 import SAMPLE_PLAYING
from gen_batch77 import TAKE_OFF_SAMPLE_WAIT_PC
from gen_batch92 import OTHER_PLAYERS_BITS, SOUND_WAIT_PCS, TYPE_BARRED, _retide, _scene, _scratch
from gen_batch93 import MOUNTAIN_TILES
from gen_batch40 import LOOK_TILES
from gen_batch33 import MAP, TERRAIN_TILES, _tile_bank
from gen_batch7 import neighbours_of
from gen_batch62 import _set
from gen_batch91 import _record
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import (ASTRONEF, ASTRONEF_UNITS, BARGE, BOARD_COLS, BOARD_ROWS, CARGO, CARRIED, COL, COL2, CRAB, DESTROYED, FLAGS, FREE, G,
                   HEX_FLAGS, LAYER, OWNER, PONTOON, PONTOON_MAP, REBUILDABLE, MAP_NORMAL, ROW, ROW2, SHOTS, SLOT, SUPER_TANK, TANK, TURRET, TYPE, UNIT_MAP,
                   long, word)

MOUSE_X = 0x2a1ac                                     # then MOUSE_Y: one long store moves the pointer
BOARD_SCROLL_Y = 0x2ab50                              # then BOARD_SCROLL_X
TIMER_EVENT, PANEL_ROWS_ENABLED, PANEL_Y = 0x2ae34, 0x2abf8, 0x2ad46   # PANEL_X follows PANEL_Y
PANEL_TABLE, PANEL_TEMPLATE = 0x2acba, 0x2955a        # the status panel's buttons at the panel, and as game_main lays them
RECT_STRIDE, RECT_END = 10, 0xffff
VIEW_ROW = 0x2ab6c                                    # then the view's first column
VIEW_COLS_CLEAR, VIEW_ROWS_CLEAR = 7, 9               # _in_view's: an odd column's row 0 starts left of the board
INPUT_BUTTONS_WAIT_PC, INPUT_KEY_WAIT_PC = 0x1954a, 0x19550
TERRAIN_KEY_UP_WAIT_PC = 0x15e94                      # show_hex_terrain's own release wait
TERRAIN_DONE_WAIT_PC = 0x11d74                        # ...and the loop's after it (released there already: one poll)
FREE_BUTTON_KEY_UP_PC = 0x122c4                       # the panel's free-stuck button's key wait (any click may land there)
PANEL_KEY_UP_WAIT_PC, OVERLAY_KEY_UP_WAIT_PC = 0x14cfc, 0x14cea   # handle_hotkeys'
TIME_OUT_WAIT_PC, TAKE_OFF_BEEP_WAITS = 0x137d0, (0x1318c, 0x1319a)
TAKE_OFF_BUTTONS_WAIT_PC, TAKE_OFF_KEY_WAIT_PC = 0x131a8, 0x131ae   # the take-off's press wait, its two reads
STRAY_SCANCODE = 0x1e                                 # A: in none of the loop's key cases
# the wait sites a case declares (OS_SCHED_SITE_MAX: 16): these always, the rest as its stories may reach them
SOUND_WAITS = SOUND_WAIT_PCS[:3]                      # play_sample's
TAKE_OFF_WAITS = (TAKE_OFF_SAMPLE_WAIT_PC,) + TAKE_OFF_BEEP_WAITS   # sound waits, then the press wait's
LAST_TURN = 25
STEP_TERRAIN = range(39, 60)                          # TERRAIN_CLASSES' reefs (39-46), mountains (47-59)
BACKSTOP_POLLS = 12                                   # past the script's last poll: see _settle
SETTLE_INSNS = 2_000_000_000                          # the settling run's cap: the case's own
STACK_ARGS = emu.STACK_TOP + 4                        # where the original finds its stack arguments (suite.py's ARGS)
SCRIPT_ENTRIES_MAX = 56                               # a script's own entries; the tick, clears and backstop take the rest
RIGHT, LEFT = 2, 1
STUCK = 0x01
HEX_OCCUPIED = 0x08                                   # hex_flags: a unit on the hex
ASTRONEF_FIRST = ASTRONEF_UNITS.start

# the turn loop's keys: (scancode, its own release wait or None)
K = dict(esc=(0x01, None), backspace=(0x0e, None), q=(0x10, None), w=(0x11, None), e=(0x12, None), space=(0x39, None),
         plus=(0x4e, INPUT_KEY_WAIT_PC), shift=(0x2a, TERRAIN_KEY_UP_WAIT_PC), rshift=(0x36, TERRAIN_KEY_UP_WAIT_PC),
         path=(0x41, 0x11d88), path_kp=(0x67, 0x11d88), load=(0x42, 0x11dac), load_kp=(0x68, 0x11dac),
         fire=(0x43, 0x11e06), fire_kp=(0x69, 0x11e06), capture=(0x3e, 0x11e1c), capture_kp=(0x6a, 0x11e1c),
         info=(0x3f, 0x11e32), info_kp=(0x6b, 0x11e32), rebuild=(0x3b, None), rebuild_kp=(0x6d, None),
         free=(0x3d, 0x11e56), free_kp=(0x6f, 0x11e56), mountain=(0x12, None),
         view_up=(0x22, None), view_left=(0x23, None), view_right=(0x30, None), view_down=(0x31, None),
         panel=(0x38, PANEL_KEY_UP_WAIT_PC), overlay=(0x3c, OVERLAY_KEY_UP_WAIT_PC))
DIGIT_KEYS, DIGIT_WAIT = range(0x02, 0x08), 0x11ede
MODE_KEYS = {"path": ("path", "path_kp"), "info": ("info", "info_kp"), "load": ("load", "load_kp"), "fire": ("fire", "fire_kp"),
             "capture": ("capture", "capture_kp"), "rebuild": ("rebuild", "rebuild_kp"), "free": ("free", "free_kp"),
             "mountain": ("mountain",)}
for _fn, _args in (("hex_screen_x", [ctypes.c_int16, ctypes.c_int16]), ("hex_screen_y", [ctypes.c_int16]),
                   ("translate_rect_table", [ctypes.c_int16, ctypes.c_int16, ctypes.c_uint32, ctypes.c_uint32])):
    getattr(harness._lib, _fn).argtypes = [ctypes.POINTER(ctypes.c_uint8)] + _args
harness._lib.hex_screen_x.restype = harness._lib.hex_screen_y.restype = ctypes.c_int16
harness._lib.count_turrets_left.argtypes = [ctypes.POINTER(ctypes.c_uint8), ctypes.c_int16]
harness._lib.count_turrets_left.restype = ctypes.c_int16

# ---- the pinned cases: a story each, aimed at a path the drawn stories rarely or never reach (STATUS, "Mutation
# rerun, 2026-12-04"); appended after the drawn cases, so those hash the same
ROBOT_KEY, ROBOT_KEY_UP_WAIT_PC, ROBOT_KEY_DOWN_WAIT_PC = 0x24, 0x1461a, 0x14622
RETURN, ESC_KEY = 0x1c, 0x01
LOOK_BUTTON, TAKE_OFF_BUTTON, LAST_TURN_PANEL_ROWS = 12, 11, 4
TAKE_OFF_BASE_COST, CAPTURE_COST = 4, 1
PINS = ("robot", "look", "takeoff_exact", "takeoff_short", "takeoff_button", "fire_hold", "fire_pontoon", "fire_row",
        "info_hold", "move_qw",
        "qw_bare", "capture_set", "capture_barge", "crab_super")
PIN_CASES = 6                                         # cases per pinned story
# the sprite banks the turn's drawing reads that batch 92's scene leaves unset (a sprite drawn from address 0 shows
# nothing, so a mutant of what is drawn there survived): the fire marks' and the shot's flash, given the scene's
# 64-sprite unit bank. Not the terrain look's ($2AF04): its class sprites run to index 75, past that bank's end
UNSET_BANKS, UNIT_BANK_POINTER = (0x2aeea, 0x2aeee), 0x2b10c


class Script:
    """the stores being built, the poll they have reached, and the arrivals so far at each release site"""

    def __init__(self, rng, shift):
        self.rng, self.shift, self.entries, self.poll, self.arrivals = rng, shift, [], 1, {}
        self.sounds, self.sites = set(SOUND_WAITS), set()     # the sound waits the run may reach, its other sites

    def store(self, nth, addr, width, value, pc=SELECT_POLL_PC):
        self.entries.append({"pc": pc + self.shift, "nth": nth, "addr": addr + self.shift, "width": width, "value": value})

    def idle(self, polls=None):
        self.poll += self.rng.choice((0, 0, 1, 2, 4)) if polls is None else polls

    def key(self, scancode, site=None):
        """the key down for two polls, and released at its own wait's next arrival too"""
        self.store(self.poll, LAST_KEY, 1, scancode)
        self.store(self.poll + 2, LAST_KEY, 1, 0)
        if site:
            self.arrivals[site] = self.arrivals.get(site, 0) + 1
            self.store(self.arrivals[site], LAST_KEY, 1, 0, pc=site)
        self.poll += 3
        self.idle()

    def named(self, name):
        if name in ("shift", "rshift"):
            self.sites.add(TERRAIN_DONE_WAIT_PC)
        self.key(*K[name])

    def point(self, x, y):
        """the pointer to board position (x, y) -- the scene's board scroll is 0 -- at this poll"""
        self.store(self.poll, MOUSE_X, 4, (x & 0xffff) << 16 | (y & 0xffff))
        self.poll += 2

    def click(self, x, y, button=RIGHT):
        self.point(x, y)
        self.store(self.poll, MOUSE_BUTTONS, 1, button)
        self.store(self.poll + 2, MOUSE_BUTTONS, 1, 0)
        self.poll += 3
        self.idle()

    def end(self, expired):
        if expired:
            self.sounds.add(TIME_OUT_WAIT_PC)
        self.store(self.poll + self.rng.choice((0, 1, 3)), TIMER_EVENT, 2, 2 if expired else 1)


def _hex_point(rng, scratch, col, row):
    """a board position inside hex (col, row), as recentre / the path's snap compute a hex's centre"""
    x = harness._lib.hex_screen_x(scratch, col, row) + 15
    y = harness._lib.hex_screen_y(scratch, col) + 15
    return x + rng.randint(-4, 4), y + rng.randint(-4, 4)


def _view(pokes, shift):
    """(first column, first row): the scene pokes VIEW_ROW as a long, the row then the column (a VIEW_COL word an
    earlier layer left is overridden)"""
    view = pokes[VIEW_ROW + shift]
    return int.from_bytes(view[2:4], "big"), int.from_bytes(view[:2], "big")


def _in_view(pokes, shift, col, row):
    """a hex whose clicks stay clear of edge_scroll's edges: its centre (_hex_point's, give or take 4 pixels) inside
    the board's 2..EDGE_RIGHT x 2..EDGE_BOTTOM, so a click never scrolls the view under the next one"""
    view_col, view_row = _view(pokes, shift)
    return 0 <= col - view_col <= VIEW_COLS_CLEAR and (col & 1) <= row - view_row <= VIEW_ROWS_CLEAR


def _units(pokes, shift, test):
    return [u for u in range(1, 0x55) if test(u) and _in_view(pokes, shift, _record(pokes, u, COL), _record(pokes, u, ROW))]


def _unit_point(rng, pokes, shift, scratch, unit):
    return _hex_point(rng, scratch, _record(pokes, unit, COL), _record(pokes, unit, ROW))


def _neighbour_point(rng, scratch, col, row):
    dc, dr = rng.choice(((0, -1), (0, 1), (-1, 0), (1, 0), (-1, 1 - 2 * (col & 1)), (1, 1 - 2 * (col & 1))))
    return _hex_point(rng, scratch, min(max(col + dc, 0), BOARD_COLS - 1), min(max(row + dr, 0), BOARD_ROWS - 1))


def _panel_button(rng, scratch, button):
    """a point inside the status panel's button `button` (find_rect_at's {id, x0, x1, y0, y1}), or None"""
    at = PANEL_TABLE
    while int.from_bytes(bytes(scratch[at:at + 2]), "big") != RECT_END:
        fields = [int.from_bytes(bytes(scratch[at + 2 * k:at + 2 * k + 2]), "big", signed=True) for k in range(5)]
        if fields[0] == button:
            return rng.randint(fields[1], fields[2]), rng.randint(fields[3], fields[4])
        at += RECT_STRIDE
    return None


HOTKEYS = ("esc", "q", "w", "e", "backspace", "plus", "shift", "rshift", "view_up", "view_left", "view_right", "view_down",
           "panel", "overlay")
STORIES = ("path", "path", "path", "info", "load", "fire", "fire", "capture", "rebuild", "mountain", "free", "keys", "panel",
           "takeoff")


def _word(scratch, at):
    return int.from_bytes(bytes(scratch[at:at + 2]), "big")


def _hex_flags(pokes, hx):
    return int.from_bytes(pokes[HEX_FLAGS][2 * hx:2 * hx + 2], "big")


def _lift(pokes, units, unit):
    """the unit off the unit map (both of a barge's hexes)"""
    for col_at, row_at in ((COL, ROW), (COL2, ROW2)):
        hx = _record(pokes, unit, col_at) * BOARD_ROWS + _record(pokes, unit, row_at)
        if hx < len(units) and units[hx] == unit:
            units[hx] = 0


def _gather(rng, pokes, shift, player):
    """a skirmish in view: some of the player's units around an anchor hex, other players' units among them (a
    target with two shooters next to it, a capture), now and then the player's astronef and a turret to rebuild, a
    unit stuck, mountains around; batch 61's units are spread over the whole board and few fall in the view"""
    view_col, view_row = _view(pokes, shift)
    units = bytearray(pokes[UNIT_MAP])
    anchor = (view_col + rng.randint(2, 6)) * BOARD_ROWS + view_row + rng.randint(2, 7)
    ring = [hx for hx in neighbours_of(*divmod(anchor, BOARD_ROWS))]
    outer = [hx for at in ring for hx in neighbours_of(*divmod(at, BOARD_ROWS)) if hx != anchor and hx not in ring]
    spots = [anchor] + rng.sample(ring, len(ring)) + rng.sample(sorted(set(outer)), len(set(outer)))
    spots = [hx for hx in dict.fromkeys(spots) if _in_view(pokes, shift, *divmod(hx, BOARD_ROWS)) and not units[hx]]
    single = (lambda u: _record(pokes, u, TYPE) not in (BARGE, ASTRONEF) and not _record(pokes, u, FLAGS) & CARRIED)
    theirs = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, OWNER) not in (0, player) and single(u)]
    mine = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, OWNER) == player and single(u)]
    chosen = rng.sample(theirs, min(len(theirs), rng.randint(1, 3)))
    chosen[1:1] = rng.sample(mine, min(len(mine), rng.randint(2, 5)))
    if rng.random() < 0.5:
        chosen.insert(rng.randrange(1, len(chosen) + 1), ASTRONEF_FIRST - 1 + player)
    players = int.from_bytes(pokes[G["num_players"] + shift], "big")
    active = {q for q in range(1, players + 1) if int.from_bytes(pokes[G["player_active"] + shift][2 * q:2 * q + 2], "big")}
    # another's astronef next to the player's units, its turrets down -- while two players stay active without its
    # owner, since capture_astronef ends the game (end_of_game, which never comes back) when one is left
    rivals = [a for a in ASTRONEF_UNITS if _record(pokes, a, OWNER) in active - {player} and len(active - {_record(pokes, a, OWNER)}) > 1]
    rival = rng.choice(rivals) if rivals and rng.random() < 0.4 else None
    if rival:
        chosen.insert(1, rival)                   # in the anchor's ring, among the player's units
    down = _record(pokes, rival, SLOT) if rival and rng.random() < 0.85 else None
    for slot in set(range(1, 5)) - {player}:      # no other slot capturable (find_capturable_astronef finds any)
        turrets = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, TYPE) == TURRET and _record(pokes, u, SLOT) == slot]
        for turret in turrets:
            if slot == down:
                _set(pokes, turret, FLAGS, [_record(pokes, turret, FLAGS) | DESTROYED])
        if slot != down and turrets and all(_record(pokes, u, FLAGS) & DESTROYED for u in turrets):
            _set(pokes, turrets[0], FLAGS, [FREE])
    for unit, hx in zip(chosen, spots):
        _lift(pokes, units, unit)
        units[hx] = unit
        _set(pokes, unit, COL, list(divmod(hx, BOARD_ROWS)))
        flags = _record(pokes, unit, FLAGS)
        if _record(pokes, unit, OWNER) == player:
            kind = _record(pokes, unit, TYPE)
            flags = (rng.choice((FREE, DESTROYED, DESTROYED | REBUILDABLE)) if kind == TURRET
                     else rng.choice((FREE, FREE, FREE, STUCK)) if kind != ASTRONEF else flags)
        _set(pokes, unit, FLAGS, [flags])
        if _record(pokes, unit, TYPE) <= TURRET:
            _set(pokes, unit, SHOTS, [rng.choice((0, 1, 2, 2, 2))])   # ready_shooter wants one shot, two for a pair
    barges = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, TYPE) == BARGE and _record(pokes, u, OWNER)
              and not _record(pokes, u, FLAGS) & CARRIED]
    for barge in rng.sample(barges, min(len(barges), rng.choice((0, 1, 1, 2)))):   # a barge's two hexes, a row apart
        tails = [hx for hx in spots[len(chosen):] if not units[hx] and not units[hx + 1] and hx % BOARD_ROWS < BOARD_ROWS - 1
                 and _in_view(pokes, shift, *divmod(hx + 1, BOARD_ROWS))]
        if tails:
            hx = rng.choice(tails)
            _lift(pokes, units, barge)
            units[hx] = units[hx + 1] = barge
            _set(pokes, barge, COL, list(divmod(hx, BOARD_ROWS)) + list(divmod(hx + 1, BOARD_ROWS)))
    pokes[UNIT_MAP] = bytes(units)
    if rng.random() < 0.4:
        terrain = bytearray(pokes[MAP])
        for hx in rng.sample(spots, min(len(spots), rng.randint(2, 6))):
            terrain[hx] = rng.choice(MOUNTAIN_TILES)
        pokes[MAP] = bytes(terrain)
    if rng.random() < 0.6:                    # mode 6's steps: mountain and reef values of the normal-tide map
        normal = bytearray(pokes[MAP_NORMAL])
        for hx in rng.sample(spots, min(len(spots), rng.randint(2, 8))):
            normal[hx] = rng.choice(STEP_TERRAIN)
        pokes[MAP_NORMAL] = bytes(normal)
    pokes[TERRAIN_TILES] = _tile_bank(rng, LOOK_TILES, 1)   # show_hex_terrain's class sprites reach index 75 (batch 40's)
    _retide(pokes, shift)


def _story(rng, script, pokes, shift, scratch, player):
    """one key and the clicks it leads to"""
    mine = _units(pokes, shift, lambda u: _record(pokes, u, OWNER) == player)
    theirs = _units(pokes, shift, lambda u: _record(pokes, u, OWNER) not in (0, player))
    anyone = mine + theirs

    def pick(units):
        return _unit_point(rng, pokes, shift, scratch, rng.choice(units)) if units else (rng.randrange(20, 280), rng.randrange(20, 180))

    def mode_key(story):
        script.named(rng.choice(MODE_KEYS[story]))

    kind = rng.choice(STORIES)
    if kind == "path":
        if rng.random() < 0.5:
            mode_key("path")
        movers = [u for u in mine if _record(pokes, u, TYPE) not in (ASTRONEF, TURRET)]
        unit = rng.choice(movers) if movers else None
        script.click(*pick([unit] if unit else anyone))
        if unit:
            col, row = _record(pokes, unit, COL), _record(pokes, unit, ROW)
            for _ in range(rng.choice((1, 2, 3))):
                script.point(*_neighbour_point(rng, scratch, col, row))
                script.idle(2)
        end = rng.choice(("right", "left", "esc", "backspace"))
        if end == "esc":
            script.named("esc")
        elif end == "backspace":
            script.named("backspace")
        else:
            x, y = _neighbour_point(rng, scratch, _record(pokes, unit, COL), _record(pokes, unit, ROW)) if unit else pick(anyone)
            script.click(x, y, RIGHT if end == "right" else LEFT)
    elif kind == "info":
        mode_key("info")
        script.click(*pick(anyone))
        for _ in range(rng.choice((0, 1, 2))):
            if rng.random() < 0.5:
                script.named(rng.choice(("q", "w")))
            else:
                script.click(rng.randrange(0, 320), rng.randrange(0, 200))
    elif kind == "load":
        mode_key("load")
        carriers = [u for u in mine if _record(pokes, u, TYPE) in (CRAB, BARGE, ASTRONEF, TURRET, 7)]
        script.click(*pick(carriers or anyone))
        for _ in range(rng.choice((0, 1, 2))):
            script.click(rng.randrange(0, 320), rng.randrange(0, 200), rng.choice((RIGHT, LEFT)))
    elif kind == "fire":
        mode_key("fire")
        shooters = [u for u in mine if _record(pokes, u, TYPE) <= TURRET]
        ready = [u for u in shooters if _record(pokes, u, SHOTS) and not _record(pokes, u, FLAGS) & STUCK]   # ready_shooter's
        pairs = []                                # (target, two shooters within two hexes of it)
        for target in theirs:
            col, row = _record(pokes, target, COL), _record(pokes, target, ROW)
            near = {hx for at in neighbours_of(col, row) for hx in neighbours_of(*divmod(at, BOARD_ROWS)) + [at]}
            close = [u for u in ready if _record(pokes, u, COL) * BOARD_ROWS + _record(pokes, u, ROW) in near]
            if len(close) > 1:
                pairs.append((target, close))
        if pairs and rng.random() < 0.8:          # the shooter, the target, (a second target,) the second shooter, the shot
            target, close = rng.choice(pairs)
            first, second = rng.sample(close, 2)
            script.click(*pick([first]))
            script.click(*pick([target]))
            if rng.random() < 0.4:
                script.click(*pick(theirs))
            script.click(*pick([second]))
            script.click(*pick([target] if rng.random() < 0.7 else anyone))
        else:
            script.click(*pick(shooters or mine))
            script.click(*pick(theirs))
            script.click(*pick(shooters or mine))
            if rng.random() < 0.8:
                script.click(*pick(theirs))
        script.idle(rng.choice((2, 6, 14)))       # the explosion's frames
    elif kind == "capture":
        script.sounds.update(SOUND_WAIT_PCS[3:])  # batch 92's capture sounds
        mode_key(kind)
        ships = {hx for u in theirs if _record(pokes, u, TYPE) in (ASTRONEF, TURRET)
                 for hx in neighbours_of(_record(pokes, u, COL), _record(pokes, u, ROW))}
        crews = [u for u in mine if _record(pokes, u, TYPE) <= TURRET and _record(pokes, u, COL) * BOARD_ROWS + _record(pokes, u, ROW) in ships]
        if crews and rng.random() < 0.7:          # a unit of the player's next to another's astronef: the astronef's capture
            script.click(*pick(crews))
        else:
            script.click(*pick(rng.choice((mine, theirs, theirs, anyone))))
    elif kind == "rebuild":
        mode_key(kind)
        turrets = [u for u in mine if _record(pokes, u, TYPE) == TURRET]
        if turrets and rng.random() < 0.8:        # one of the player's turrets, now and then flagged for a rebuild
            turret = rng.choice(turrets)
            if rng.random() < 0.7:
                _set(pokes, turret, FLAGS, [DESTROYED | REBUILDABLE])
            script.click(*pick([turret]))
        else:
            script.click(*pick(rng.choice((mine, theirs, anyone))))
    elif kind in ("mountain", "free"):
        mode_key(kind)
        others = _word(scratch, OTHER_PLAYERS_BITS + 2 * player)
        movers = [u for u in mine if _record(pokes, u, TYPE) not in (ASTRONEF, TURRET)]
        options = []                              # (unit, a hex next to it the step may take)
        for unit in movers:
            col, row = _record(pokes, unit, COL), _record(pokes, unit, ROW)
            barred = _word(scratch, TYPE_BARRED + 2 * _record(pokes, unit, TYPE))
            here = _hex_flags(pokes, col * BOARD_ROWS + row)
            if kind == "free" and here & barred:
                continue
            mask = (others | HEX_OCCUPIED) if kind == "mountain" else (barred | others | HEX_OCCUPIED)
            options += [(unit, hx) for hx in neighbours_of(col, row) if not _hex_flags(pokes, hx) & mask]
        if options and rng.random() < 0.85:
            unit, hx = rng.choice(options)
            if kind == "free":                    # stuck in another player's zone, its own hex alone marked (batch 93's)
                _set(pokes, unit, FLAGS, [_record(pokes, unit, FLAGS) | STUCK])
                at = 2 * (_record(pokes, unit, COL) * BOARD_ROWS + _record(pokes, unit, ROW))
                zones = [1 << bit for bit in range(16) if others >> bit & 1] or [0x10]
                flags = bytearray(pokes[HEX_FLAGS])
                flags[at:at + 2] = word(_hex_flags(pokes, at // 2) | rng.choice(zones))
                pokes[HEX_FLAGS] = bytes(flags)
            else:
                _set(pokes, unit, FLAGS, [_record(pokes, unit, FLAGS) & ~STUCK & 0xff])
                normal = bytearray(pokes[MAP_NORMAL])
                normal[hx] = rng.choice(STEP_TERRAIN)
                pokes[MAP_NORMAL] = bytes(normal)
                _retide(pokes, shift)
            script.click(*pick([unit]))
            script.click(*_hex_point(rng, scratch, *divmod(hx, BOARD_ROWS)))
        else:
            unit = rng.choice(movers or mine) if mine else None
            script.click(*pick([unit] if unit else anyone))
            if unit:
                script.click(*_neighbour_point(rng, scratch, _record(pokes, unit, COL), _record(pokes, unit, ROW)))
    elif kind == "takeoff":
        script.sounds.update(TAKE_OFF_WAITS)
        script.sites.add(TAKE_OFF_BUTTONS_WAIT_PC)
        script.named("space")
        astronefs = [u for u in mine if _record(pokes, u, TYPE) == ASTRONEF]
        script.click(*pick(astronefs or anyone))
        # too few points: two beeps, then any press -- a key no switch case takes, let go at the next select poll
        presses = script.arrivals[TAKE_OFF_KEY_WAIT_PC] = script.arrivals.get(TAKE_OFF_KEY_WAIT_PC, 0) + 1 + rng.choice((0, 0, 2))
        script.store(presses, LAST_KEY, 1, STRAY_SCANCODE, pc=TAKE_OFF_KEY_WAIT_PC)
        script.store(script.poll, LAST_KEY, 1, 0)
        script.idle(2)
    elif kind == "panel":
        point = _panel_button(rng, scratch, rng.randrange(1, 12))
        if point:
            script.click(*point)
    else:
        for _ in range(rng.choice((1, 2, 3))):
            pick_key = rng.random()
            if pick_key < 0.3:
                script.key(rng.choice(DIGIT_KEYS), DIGIT_WAIT)
            else:
                script.named(rng.choice(HOTKEYS))


def _place(pokes, units, unit, hx):
    """a single-hex unit moved onto hex hx of the unit map being built"""
    _lift(pokes, units, unit)
    units[hx] = unit
    _set(pokes, unit, COL, list(divmod(hx, BOARD_ROWS)))


def _surround(rng, pokes, shift, player, victim_hexes, crew):
    """`crew` of the player's free single-hex units put on free in-view hexes next to the victim's hex(es); the number
    placed"""
    units = bytearray(pokes[UNIT_MAP])
    around = [hx for at in victim_hexes for hx in neighbours_of(*divmod(at, BOARD_ROWS))
              if hx not in victim_hexes and not units[hx] and _in_view(pokes, shift, *divmod(hx, BOARD_ROWS))]
    around = list(dict.fromkeys(around))
    mine = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, OWNER) == player and _record(pokes, u, TYPE) in (TANK, SUPER_TANK)
            and not _record(pokes, u, FLAGS) & CARRIED]
    placed = 0
    for unit, hx in zip(rng.sample(mine, min(len(mine), crew)), rng.sample(around, min(len(around), crew))):
        _place(pokes, units, unit, hx)
        _set(pokes, unit, FLAGS, [FREE])
        placed += 1
    pokes[UNIT_MAP] = bytes(units)
    _retide(pokes, shift)
    return placed


def _pin(rng, script, pokes, shift, scratch, player, kind):
    """the pinned story `kind`, on the scene turn_script gathered; False when the scene cannot stage it"""
    mine = _units(pokes, shift, lambda u: _record(pokes, u, OWNER) == player)
    theirs = _units(pokes, shift, lambda u: _record(pokes, u, OWNER) not in (0, player))

    def at(unit):
        return _unit_point(rng, pokes, shift, scratch, unit)

    if kind == "robot":                               # J: "ROBOT ?", answered J (the turn handed over: the loop ends) or not
        script.key(ROBOT_KEY, ROBOT_KEY_UP_WAIT_PC)
        script.sites.add(ROBOT_KEY_DOWN_WAIT_PC)
        script.store(rng.choice((1, 2, 4)), LAST_KEY, 1, rng.choice((ROBOT_KEY, ROBOT_KEY, STRAY_SCANCODE)), pc=ROBOT_KEY_DOWN_WAIT_PC)
        script.store(script.poll, LAST_KEY, 1, 0)
        script.idle(2)
    elif kind == "look":                              # the panel's look button, ended by Return (1: the turn ends) or a stray key
        point = _panel_button(rng, scratch, LOOK_BUTTON)
        if not point:
            return False
        script.click(*point)
        script.idle(rng.choice((1, 3)))
        script.store(script.poll, LAST_KEY, 1, rng.choice((RETURN, RETURN, STRAY_SCANCODE)))
        script.store(script.poll + 2, LAST_KEY, 1, 0)
        script.poll += 3
    elif kind in ("takeoff_exact", "takeoff_short"):  # the last turn: exactly the take-off's cost, or one point short
        astronef = ASTRONEF_FIRST - 1 + player
        if astronef not in mine:
            return False
        cost = TAKE_OFF_BASE_COST - harness._lib.count_turrets_left(scratch, _record(pokes, astronef, SLOT))
        if kind == "takeoff_short" and cost < 1:
            return False
        pokes[G["action_points"] + shift] = word(cost if kind == "takeoff_exact" else cost - 1)
        script.sounds.update(TAKE_OFF_WAITS)
        script.sites.add(TAKE_OFF_BUTTONS_WAIT_PC)
        script.named("space")
        script.click(*at(astronef))
        if kind == "takeoff_short":                   # the refusal's press: the left button, or Esc (scancode 1)
            if rng.random() < 0.5:
                script.store(1, MOUSE_BUTTONS, 1, LEFT, pc=TAKE_OFF_BUTTONS_WAIT_PC)
                script.store(script.poll, MOUSE_BUTTONS, 1, 0)
            else:
                script.store(1, LAST_KEY, 1, ESC_KEY, pc=TAKE_OFF_KEY_WAIT_PC)
                script.store(script.poll, LAST_KEY, 1, 0)
            script.idle(2)
    elif kind == "takeoff_button":                    # the last turn's panel row: its take-off button
        pokes[PANEL_ROWS_ENABLED + shift] = word(LAST_TURN_PANEL_ROWS)
        point = _panel_button(rng, scratch, TAKE_OFF_BUTTON)
        if not point:
            return False
        script.click(*point)
    elif kind in ("fire_hold", "fire_pontoon", "fire_row"):                         # a ready shooter and a target within its reach (a second now and
        ready = [u for u in mine if _record(pokes, u, TYPE) <= TURRET and _record(pokes, u, SHOTS)   # then), held to the
                 and not _record(pokes, u, FLAGS) & STUCK]                                           # end: the last frame
        aims = []                                                                                    # draws the marks
        for shooter in ready:
            col, row = _record(pokes, shooter, COL), _record(pokes, shooter, ROW)
            near = {hx for at_ in neighbours_of(col, row) for hx in neighbours_of(*divmod(at_, BOARD_ROWS)) + [at_]}
            targets = [u for u in theirs if _record(pokes, u, COL) * BOARD_ROWS + _record(pokes, u, ROW) in near]
            if targets:
                aims.append((shooter, targets))
        if not aims:
            return False
        shooter, targets = rng.choice(aims)
        units = bytearray(pokes[UNIT_MAP])
        col, row = _record(pokes, shooter, COL), _record(pokes, shooter, ROW)
        if kind == "fire_pontoon":                    # a pontoon on an empty hex in reach: fire_target takes the pontoon
            empty = [hx for at_ in neighbours_of(col, row) for hx in neighbours_of(*divmod(at_, BOARD_ROWS)) + [at_]
                     if not units[hx] and _in_view(pokes, shift, *divmod(hx, BOARD_ROWS))]
            pontoons = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, TYPE) == PONTOON and _record(pokes, u, OWNER) not in (0, player)]
            if not empty or not pontoons:
                return False
            hx, pontoon = rng.choice(empty), rng.choice(pontoons)
            maps = bytearray(pokes[PONTOON_MAP])
            maps[hx] = pontoon
            pokes[PONTOON_MAP] = bytes(maps)
            _set(pokes, pontoon, COL, list(divmod(hx, BOARD_ROWS)))
            _set(pokes, shooter, SHOTS, [2])          # the second target is fire_target's: two shots wanted
            _retide(pokes, shift)
            scratch = _scratch(pokes, shift)
            script.named(rng.choice(MODE_KEYS["fire"]))
            script.click(*at(shooter))
            script.click(*_unit_point(rng, pokes, shift, scratch, rng.choice(targets)))
            script.click(*_hex_point(rng, scratch, *divmod(hx, BOARD_ROWS)))
            script.idle(rng.choice((2, 4, 7)))
            return True
        if kind == "fire_row":                        # a second target in the first one's row (a column apart)
            first = rng.choice(targets)
            tcol, trow = _record(pokes, first, COL), _record(pokes, first, ROW)
            spots = [c * BOARD_ROWS + trow for c in (tcol - 1, tcol + 1) if 0 <= c < BOARD_COLS and not units[c * BOARD_ROWS + trow]
                     and _in_view(pokes, shift, c, trow)]
            others = [u for u in theirs if u != first and _record(pokes, u, TYPE) not in (BARGE, ASTRONEF)]
            if not spots or not others:
                return False
            second = rng.choice(others)
            _place(pokes, units, second, rng.choice(spots))
            pokes[UNIT_MAP] = bytes(units)
            _set(pokes, shooter, SHOTS, [2])
            _retide(pokes, shift)
            scratch = _scratch(pokes, shift)
            script.named(rng.choice(MODE_KEYS["fire"]))
            script.click(*at(shooter))
            script.click(*_unit_point(rng, pokes, shift, scratch, first))
            script.click(*_unit_point(rng, pokes, shift, scratch, second))
            script.idle(rng.choice((2, 4, 7)))
            return True
        script.named(rng.choice(MODE_KEYS["fire"]))
        script.click(*at(shooter))
        script.click(*at(rng.choice(targets)))
        if len(targets) > 1 and rng.random() < 0.5:
            script.click(*at(rng.choice(targets)))
        script.idle(rng.choice((2, 4, 7)))            # the marks' frames cycle
    elif kind in ("info_hold", "move_qw"):            # a unit's panel, Q / W pressed, held to the end
        wanted = (ASTRONEF, BARGE) if kind == "info_hold" else (CRAB, LAYER, BARGE)
        units = [u for u in mine if _record(pokes, u, TYPE) in wanted and not _record(pokes, u, FLAGS) & STUCK]
        if kind == "move_qw":                         # Q / W hand the transporter a click at the pointer, still on the
            units = [u for u in units if any(_record(pokes, u, CARGO + k) for k in range(2))]   # unit's own hex: its
                                                      # cargo taken out there, which only a loaded one shows
        if not units:
            return False
        script.named(rng.choice(MODE_KEYS["info" if kind == "info_hold" else "load"]))
        script.click(*at(rng.choice(units)))
        for _ in range(rng.choice((1, 2))):
            script.named(rng.choice(("q", "w")))
    elif kind == "qw_bare":                           # Q / W in the information or load mode with nothing picked
        script.named(rng.choice(MODE_KEYS[rng.choice(("info", "load"))]))
        for _ in range(rng.choice((1, 2))):
            script.named(rng.choice(("q", "w")))
    elif kind in ("capture_set", "capture_barge"):    # another's unit (or barge) with two or three of the player's around
        if kind == "capture_set":
            victims = [u for u in theirs if _record(pokes, u, TYPE) in (TANK, SUPER_TANK, CRAB, LAYER)]
        else:
            victims = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, TYPE) == BARGE and _record(pokes, u, OWNER) not in (0, player)
                       and _in_view(pokes, shift, _record(pokes, u, COL), _record(pokes, u, ROW))
                       and _in_view(pokes, shift, _record(pokes, u, COL2), _record(pokes, u, ROW2))]
        if not victims:
            return False
        victim = rng.choice(victims)
        hexes = [_record(pokes, victim, COL) * BOARD_ROWS + _record(pokes, victim, ROW)]
        if kind == "capture_barge":
            hexes.append(_record(pokes, victim, COL2) * BOARD_ROWS + _record(pokes, victim, ROW2))
        if _surround(rng, pokes, shift, player, hexes, rng.choice((2, 2, 3))) < 2:
            return False
        pokes[G["action_points"] + shift] = word(rng.choice((CAPTURE_COST, CAPTURE_COST, 0, 3)))
        script.sounds.update(SOUND_WAIT_PCS[3:])
        scratch = _scratch(pokes, shift)
        script.named(rng.choice(MODE_KEYS["capture"]))
        script.click(*_unit_point(rng, pokes, shift, scratch, victim))
    elif kind == "crab_super":                        # a crab carrying a super tank picked, a path stepped
        crabs = [u for u in mine if _record(pokes, u, TYPE) == CRAB and not _record(pokes, u, FLAGS) & STUCK]
        supers = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, TYPE) == SUPER_TANK]
        if not crabs or not supers:
            return False
        crab = rng.choice(crabs)
        cargo = [0, 0]
        cargo[rng.randrange(2)] = rng.choice(supers)
        _set(pokes, crab, CARGO, cargo)
        col, row = _record(pokes, crab, COL), _record(pokes, crab, ROW)
        script.click(*at(crab))
        for _ in range(rng.choice((1, 2, 3))):
            script.point(*_neighbour_point(rng, scratch, col, row))
            script.idle(2)
        script.click(*_neighbour_point(rng, scratch, col, row), rng.choice((RIGHT, LEFT)))
    return True


def pin_script(rng, shift, kind):
    """a pinned case before _settle: turn_script's scene (the last turn for a take-off), the pinned story, the timer's
    event; None when the scene cannot stage it"""
    pokes = _scene(rng, shift)
    player = int.from_bytes(pokes[G["current_player"] + shift], "big")
    pokes[BOARD_SCROLL_Y + shift] = word(0) + word(0)
    pokes[G["turn_number"] + shift] = word(LAST_TURN if kind.startswith("takeoff") else rng.randint(3, 24))
    pokes[G["action_points"] + shift] = word(rng.choice((3, 5, 10, 15)))
    pokes[PANEL_ROWS_ENABLED + shift] = word(rng.randrange(5))
    pokes[TIMER_EVENT + shift] = word(0)
    pokes[LAST_KEY + shift], pokes[MOUSE_BUTTONS + shift] = b"\0", b"\0"
    pokes[PANEL_Y + shift] = word(rng.randrange(0, 60)) + word(rng.randrange(0, 200))
    _gather(rng, pokes, shift, player)
    _panel_table(pokes, shift)
    pokes.update({bank + shift: pokes[UNIT_BANK_POINTER + shift] for bank in UNSET_BANKS})
    script = Script(rng, shift)
    script.idle(rng.choice((0, 1, 3)))
    if not _pin(rng, script, pokes, shift, _scratch(pokes, shift), player, kind):
        return None
    script.end(False)
    return None if len(script.entries) > SCRIPT_ENTRIES_MAX else (pokes, script)


def _panel_table(pokes, shift):
    """the status panel's buttons at the panel, as game_main lays them out (translate_rect_table's C)"""
    scratch = _scratch(pokes, shift)
    y, x = int.from_bytes(pokes[PANEL_Y + shift][:2], "big", signed=True), int.from_bytes(pokes[PANEL_Y + shift][2:], "big", signed=True)
    harness._lib.translate_rect_table(scratch, x, y, PANEL_TABLE, PANEL_TEMPLATE)
    end = PANEL_TABLE
    while int.from_bytes(bytes(scratch[end:end + 2]), "big") != RECT_END:
        end += RECT_STRIDE
    pokes[PANEL_TABLE + shift] = bytes(scratch[PANEL_TABLE:end + 2])


def _original_polls(pokes, shift, function, args, schedule, sites):
    """the arrivals at each site on the ORIGINAL's run of the case (emu.run, not the C: under mutate.py the C is the
    mutant, and a scratch run of it would drop exactly the scripts that tell it apart -- docs/gotchas.md), or None when
    the run is refused for anything but a store that never came due"""
    image = {k: v for k, v in pokes.items() if isinstance(k, int)}
    regs = dict(project.current().batch.entry_regs)
    if function.regs:
        glued, stacked = cases.register_glue(function, args)
        regs.update(glued)
        if stacked:
            image[STACK_ARGS] = stacked
    else:
        image[STACK_ARGS] = cases.stack_bytes(function, args)
    try:
        _, _, out = emu.run(harness.make_image(image), function.entry, regs, max_insns=SETTLE_INSNS, schedule=schedule,
                            wait_sites=sites, hw_seed=pokes.get(HW_SEED))
        return dict(zip(sites, out["sched_site_arrivals"]))
    except RuntimeError as refusal:
        if "never came due" not in str(refusal) or "did not reach" in str(refusal) or "has no model" in str(refusal):
            return None
    return {pc: emu._LIB.osh_sched_site_arrivals(i) for i, pc in enumerate(sites)}


def _settle(rng, pokes, shift, args, script, name="human_turn_loop"):
    """the swaps' tick and the sound waits' repeating clears; the original's run of the case says whether the script
    runs to the timer's event (else None) and which of the sites it reached"""
    _flip(rng, shift, pokes, ticking=True, schedule=script.entries)
    base = pokes[SCHEDULE]
    # every sound wait ends at its first poll, and so does wait_input_released (the press let go by then: an
    # astronef's capture, the take-off's beeps wait there)
    releases = ((SAMPLE_PLAYING, 2, pc) for pc in sorted(script.sounds))
    clears = [{"pc": pc + shift, "nth": 1, "addr": addr + shift, "width": width, "value": 0, "every": True, "store": True}
              for addr, width, pc in (*releases, (MOUSE_BUTTONS, 1, INPUT_BUTTONS_WAIT_PC), (LAST_KEY, 1, INPUT_KEY_WAIT_PC))]
    fixed = ({SELECT_POLL_PC, SWAP_VBL_WAIT_PC, INPUT_BUTTONS_WAIT_PC, INPUT_KEY_WAIT_PC, FREE_BUTTON_KEY_UP_PC} | script.sites
             | script.sounds)
    sites = sorted({e["pc"] for e in base} | {pc + shift for pc in fixed})
    if len(sites) > 16:
        return None
    # the settling run's alone: the timer's event again soon after the script's own, so a script the loop outlives is
    # rejected at once rather than after the kit's poll cap of full redraws
    backstop = {"pc": SELECT_POLL_PC + shift, "nth": script.poll + BACKSTOP_POLLS, "addr": TIMER_EVENT + shift, "width": 2,
                "value": 1, "every": True, "store": True}
    if len(base) + len(clears) + 1 > emu.SCHED_MAX:
        return None
    polls = _original_polls(pokes, shift, catalog.BY_NAME[name], args, base + clears + [backstop], sites)
    if polls is None or polls[SELECT_POLL_PC + shift] >= backstop["nth"]:
        return None
    reached = {pc for pc, n in polls.items() if n}
    if len(reached) > 16:
        return None
    # an entry whose arrival never comes makes no store: dropped (the oracle refuses a schedule that names one)
    due = [e for e in base if e.get("every") or e["nth"] <= polls[e["pc"]]]
    pokes[SCHEDULE] = [e for e in due if e["pc"] in reached] + [c for c in clears if c["pc"] in reached]
    pokes[WAIT_SITES] = sorted(reached)
    return pokes



def turn_script(rng, shift, points, first_poll=1, max_stories=3):
    """a case's scene and script before _settle: the move scene with its skirmish gathered, the turn's action points
    (`points(rng, pokes, player)`, drawn after the turn number as batch 118's cases always were), one to three stories,
    the timer's event; None for a script past the schedule's room. `first_poll`: the loop's first poll at poll_select_input's
    site, past a caller's own polls there; `max_stories` caps the drawn number of stories"""
    pokes = _scene(rng, shift)
    player = int.from_bytes(pokes[G["current_player"] + shift], "big")
    pokes[BOARD_SCROLL_Y + shift] = word(0) + word(0)
    pokes[G["turn_number"] + shift] = word(rng.choice((LAST_TURN, rng.randint(3, 24))))
    pokes[G["action_points"] + shift] = word(points(rng, pokes, player))
    pokes[PANEL_ROWS_ENABLED + shift] = word(rng.randrange(5))
    pokes[TIMER_EVENT + shift] = word(0)
    pokes[LAST_KEY + shift], pokes[MOUSE_BUTTONS + shift] = b"\0", b"\0"
    pokes[PANEL_Y + shift] = word(rng.randrange(0, 60)) + word(rng.randrange(0, 200))
    _gather(rng, pokes, shift, player)
    _panel_table(pokes, shift)
    pokes.update({bank + shift: pokes[UNIT_BANK_POINTER + shift] for bank in UNSET_BANKS})
    scratch = _scratch(pokes, shift)
    script = Script(rng, shift)
    script.poll = first_poll
    script.idle(rng.choice((0, 1, 3)))
    for _ in range(min(rng.choice((1, 2, 2, 3)), max_stories)):
        _story(rng, script, pokes, shift, scratch, player)
    script.end(rng.random() < 0.3)
    return None if len(script.entries) > SCRIPT_ENTRIES_MAX else (pokes, script)


def play_turn_regs(rng):
    """d4 / d5 as play_turn leaves them: its points, the tide"""
    return [rng.randrange(0, 16), rng.randrange(0, 3)]


DRAWN_CASES = 160


@case("human_turn_loop", count=DRAWN_CASES + PIN_CASES * len(PINS), poison=False, max_insns=2_000_000_000, shards=4)
def human_turn_loop(rng, shift):
    """the drawn stories' cases, then PIN_CASES of each pinned story"""
    made = 0
    while made < DRAWN_CASES and not shift:
        drawn = turn_script(rng, shift, lambda rng, pokes, player: rng.choice((0, 1, 2, 3, 5, 10, 15)))
        if drawn is None:
            continue
        pokes, script = drawn
        args = play_turn_regs(rng)
        if _settle(rng, pokes, shift, args, script) is None:
            continue
        made += 1
        yield args, pokes
    for kind in PINS:
        pinned = 0
        for _ in range(400):
            if pinned == PIN_CASES or shift:
                break
            drawn = pin_script(rng, shift, kind)
            if drawn is None:
                continue
            pokes, script = drawn
            args = play_turn_regs(rng)
            if _settle(rng, pokes, shift, args, script) is None:
                continue
            pinned += 1
            yield args, pokes
