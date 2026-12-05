"""Case generators for batch 82: human_choose_landing, a human player's landing site, scripted as the kit's scheduled
writes (the user's plan for the human screens, as batches 80-81).

Polls of poll_select_input are counted across the run: the opening wait for a release (one), the overview's single
pass (two: TIMER_EVENT is set, so it leaves after it), then two a pass of the landing loop (the left-click test, then
the right-click one). The descent's swaps (the view scrolled from (0, 0), the landing path) go through the kit's
repeating tick. A session is a few passes with the marker at the path's end, left clicks that turn the astronef (each
cuts the looping sound twice), now and then a right click that fails (a sea hex, a zone already taken, or a turret's
hex out of the zone), then a right click on a hex prepared to take it: the hex and its six neighbours land or mountain
in a free zone, far enough inside the board that every turret fits. Every sound start that cuts a playing one waits at
play_sample's CUT_WAIT_PC; the touchdown and step sounds' own waits end by a store, or by a left click. Mouse moves are
stores a poll ahead, since a pass reads the mouse before it polls. Host only.
"""
import ctypes

import harness
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch23 import _scene
from gen_batch33 import MAP, VIEW_ROW
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch60 import SAMPLE_PLAYING, _state as _sound
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import BOARD_ROWS, G, word

MOUSE_X, MOUSE_Y = 0x2a1ac, 0x2a1ae
BOARD_SCROLL_X, BOARD_SCROLL_Y = 0x2ab52, 0x2ab50
TIMER_EVENT, EDGE_SCROLL_DELAY = 0x2ae34, 0x29060
OVERVIEW_BANKS, SHARED_BANK = (0x2b110, 0x2b1bc, 0x2b122), 0x2b108   # draw_overview's banks, as batch 43
LANDING_ZONE_MAP = 0x71400                        # world.py's landing-zone map
CUT_WAIT_PC, TOUCHDOWN_WAIT_PC, STEP_WAIT_PC = 0x2495e, 0x16eaa, 0x16ed0
HOT_SPOT = 15                                     # LANDING_HOT_SPOT: the mouse to the hex under the hull
OPENING_POLLS = 1 + 2                             # the release wait, the overview's pass
TERRAIN_KINDS = 8                                 # the scene's terrain bank (batch 33): values 0-7 only
SITES = range(1, 15)
SITE_COLS, SITE_ROWS = range(3, 34), range(3, 21)   # a hex whose neighbours all sit inside the turrets' rim
LEFT, RIGHT = 1, 2
SCROLL_MAX = 4          # the view near (0, 0): the descent scrolls a frame a hex, and turn_landing chains two landings in one ledger

for _name, _args in (("hex_at_screen", [ctypes.c_int16] * 3 + [ctypes.POINTER(ctypes.c_int16)] * 2),
                     ("terrain_class", [ctypes.c_int16])):
    getattr(harness._lib, _name).argtypes = [ctypes.POINTER(ctypes.c_uint8)] + _args
harness._lib.terrain_class.restype = ctypes.c_uint32
_IMAGE = harness.candidate_image(harness.make_image({}))
_CLASS = [harness._lib.terrain_class(_IMAGE, value) & 0xffff for value in range(TERRAIN_KINDS)]
LANDABLE = [v for v in range(TERRAIN_KINDS) if _CLASS[v] in (0, 3)]   # TERRAIN_LAND / TERRAIN_MOUNTAIN
SEA = [v for v in range(TERRAIN_KINDS) if _CLASS[v] not in (0, 3)]
HEX_STEP_ROWS_EVEN, HEX_STEP_COLS, HEX_STEP_ROWS_ODD = 0x29082, 0x2908e, 0x2909a   # hex_step's tables, by direction


def _steps(table):
    return [int.from_bytes(bytes(_IMAGE[table + 2 * d:table + 2 * d + 2]), "big", signed=True) for d in range(6)]


NEIGHBOURS = {odd: list(zip(_steps(HEX_STEP_COLS), _steps(HEX_STEP_ROWS_ODD if odd else HEX_STEP_ROWS_EVEN))) for odd in (0, 1)}


def _hex_under(pokes, x, y, view_col):
    """the hex a click at (x, y) lands on, from the C on the case's image (hex_at_screen reads VIEW_ROW)"""
    scratch = harness.candidate_image(harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)}))
    col, row = ctypes.c_int16(), ctypes.c_int16()
    harness._lib.hex_at_screen(scratch, x + HOT_SPOT, y + HOT_SPOT, view_col, ctypes.byref(col), ctypes.byref(row))
    return col.value, row.value


def _cluster(col, row):
    return [(col, row)] + [(col + dc, row + dr) for dc, dr in NEIGHBOURS[col & 1]]


def _paint(pokes, hexes, terrain=None, zone=None):
    """terrain values (one per hex, or None) and the zone on the given hexes"""
    terrain_map, zones = bytearray(pokes[MAP]), bytearray(pokes[LANDING_ZONE_MAP])
    for n, (col, row) in enumerate(hexes):
        hx = col * BOARD_ROWS + row
        if terrain is not None:
            terrain_map[hx] = terrain[n]
        if zone is not None:
            zones[hx] = zone
    pokes.update({MAP: bytes(terrain_map), LANDING_ZONE_MAP: bytes(zones)})


def _store(shift, pc, nth, addr, value, width=1):
    return {"pc": pc + shift, "nth": nth, "addr": addr + shift, "width": width, "value": value}


def _mouse(shift, nth, x, y):
    return [_store(shift, SELECT_POLL_PC, nth, MOUSE_X, x, 2), _store(shift, SELECT_POLL_PC, nth, MOUSE_Y, y, 2)]


class Script:
    """the scheduled stores of one run's landings, with each wait site's running arrival count: poll_select_input's
    polls, the cuts at play_sample's CUT_WAIT_PC, the touchdown's and the step sound's re-reads"""

    def __init__(self, rng, shift, poll=0):
        self.rng, self.shift, self.stores = rng, shift, []
        self.poll, self.cuts, self.touchdowns, self.steps = poll, 0, 0, 0

    def select(self, nth, addr, value, width=1):
        self.stores.append(_store(self.shift, SELECT_POLL_PC, nth, addr, value, width))

    def cut(self):
        """a sound start that waits out the playing one"""
        self.cuts += 1 + self.rng.choice((0, 0, 1))
        self.stores.append(_store(self.shift, CUT_WAIT_PC, self.cuts, SAMPLE_PLAYING, 0, 2))

    def landing(self, pokes, player, view, zone, other_zone, taken, used, markable, entry_d4=0):
        """one human_choose_landing session for `player` (the view (col, row) it starts from), its target hex in `zone`
        painted on the case's maps; the poll counter left after its last poll. `taken` (the landing sites by player)
        may gain `other_zone` in one of the `markable` players' slots (none that lands before this one), `used`
        (hexes already painted) gains its own. `entry_d4` nonzero (the caller's leftover d4: include/regs.h) adds
        the overview's release wait, one poll. Returns (still playing, button down) at
        its end, or None when the drawn positions do not fit (the caller redraws the case)."""
        rng, shift = self.rng, self.shift
        view_col, view_row = view
        scratch = {**pokes, VIEW_ROW + shift: word(view_row) + word(view_col)}
        x, y = rng.randrange(40, 200), rng.randrange(30, 150)
        col, row = _hex_under(scratch, x, y, view_col)
        if not _free(col, row, used):
            return None
        used.append((col, row))
        target = _cluster(col, row)
        _paint(pokes, target, [rng.choice(LANDABLE) for _ in target], zone)
        fail = rng.choice((None, None, "sea", "taken", "turret_zone", "turret_sea"))
        if fail:
            bad_x, bad_y = rng.randrange(40, 200), rng.randrange(30, 150)
            bad_col, bad_row = _hex_under(scratch, bad_x, bad_y, view_col)
            if not _free(bad_col, bad_row, used):
                return None
            used.append((bad_col, bad_row))
            bad = _cluster(bad_col, bad_row)
            terrain = [rng.choice(LANDABLE) for _ in bad]
            if fail == "sea":
                terrain[0] = rng.choice(SEA)
            elif fail == "taken":                     # another player already landed in that zone
                taken[rng.choice(markable)] = other_zone
            elif fail == "turret_sea":                # every neighbour sea: the first turret's hex fails, either way round
                terrain[1:] = [rng.choice(SEA) for _ in bad[1:]]
            _paint(pokes, bad, terrain, other_zone)
            if fail == "turret_zone":                 # every neighbour out of the zone
                _paint(pokes, bad[1:], zone=0)

        self.select(self.poll + 2, TIMER_EVENT, 1, 2)   # the overview's first poll (after the release wait): it leaves
        self.poll += OPENING_POLLS + (1 if entry_d4 else 0)
        for _ in range(rng.choice((1, 1, 2))):        # idle passes, the marker at the path's end
            self.poll += 2
        for _ in range(rng.choice((0, 0, 1, 2))):     # a left click turns it, let go at the pass's second poll
            self.select(self.poll + 1, MOUSE_BUTTONS, LEFT)
            self.select(self.poll + 2, MOUSE_BUTTONS, 0)
            self.cut(), self.cut()
            self.poll += 2
        if fail:                                      # moved there, a right click that fails, let go, an idle pass
            self.stores += _mouse(shift, self.poll, bad_x, bad_y)
            self.select(self.poll + 1, MOUSE_BUTTONS, RIGHT)
            self.select(self.poll + 3, MOUSE_BUTTONS, 0)
            self.poll += 4
        self.stores += _mouse(shift, self.poll, x, y)
        self.select(self.poll + 1, MOUSE_BUTTONS, RIGHT)
        self.cut()
        self.poll += 2
        end = rng.choice(("sounds", "sounds", "touchdown_click", "step_click"))
        if end == "touchdown_click":                  # a left click while the touchdown plays: its re-reads, one a poll
            reads = rng.choice((1, 2))
            self.touchdowns += reads
            self.select(self.poll + reads, MOUSE_BUTTONS, LEFT)
            self.poll += reads
            return True, LEFT
        waited = rng.choice((0, 0, 1, 2))             # passes of the touchdown's wait, each with its poll
        self.touchdowns += 1 + waited
        self.stores.append(_store(shift, TOUCHDOWN_WAIT_PC, self.touchdowns, SAMPLE_PLAYING, 0, 2))
        self.poll += waited
        reads = rng.choice((1, 2))
        if end == "step_click":
            self.steps += reads
            self.select(self.poll + reads, MOUSE_BUTTONS, LEFT)
            self.poll += reads
            return True, LEFT
        self.steps += reads
        self.stores.append(_store(shift, STEP_WAIT_PC, self.steps, SAMPLE_PLAYING, 0, 2))
        self.poll += reads - 1
        return False, RIGHT

    def finish(self, pokes, *more_sites):
        _flip(self.rng, self.shift, pokes, ticking=True, schedule=self.stores, polled=True)
        sites = {CUT_WAIT_PC, TOUCHDOWN_WAIT_PC, STEP_WAIT_PC, *more_sites}
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {site + self.shift for site in sites})


def _free(col, row, used):
    """a hex whose neighbours all sit inside the turrets' rim, its cluster clear of the clusters already painted"""
    return col in SITE_COLS and row in SITE_ROWS and all(abs(col - c) >= 3 or abs(row - r) >= 3 for c, r in used)


def landing_scene(rng, shift):
    """batch 39's board with batch 60's sound state, the overview's banks, the scroll at 0 and nothing pressed"""
    _, pokes = _scene(rng, shift)
    _board(rng, shift, pokes)
    pokes.update(_sound(rng, shift))
    for pointer in OVERVIEW_BANKS:
        pokes[pointer + shift] = pokes[SHARED_BANK + shift]
    pokes.update({BOARD_SCROLL_X + shift: word(0), BOARD_SCROLL_Y + shift: word(0), EDGE_SCROLL_DELAY + shift: word(0),
                  MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
    return pokes


def near_view(rng):
    """(col, row) near (0, 0), the column even: the overview gives such a view back unchanged"""
    return rng.randrange(0, SCROLL_MAX + 1, 2), rng.randrange(0, SCROLL_MAX + 1)


@case("human_choose_landing", count=60, poison=False, max_insns=1_500_000_000)
def human_choose_landing(rng, shift):
    # Script finds the clicked hexes with the host C on a scratch image at the Ghidra addresses (gen_batch82._hex_under):
    # drawn at shift 0 only (test_splice runs them there)
    while not shift:
        pokes = landing_scene(rng, shift)
        players = int.from_bytes(pokes[G["num_players"] + shift], "big")
        player = rng.randint(1, players)
        view = near_view(rng)
        pokes.update({VIEW_ROW + shift: word(view[1]) + word(view[0]), G["current_player"] + shift: word(player),
                      TIMER_EVENT + shift: word(0)})
        zone, other_zone = rng.sample(SITES, 2)
        taken = [rng.choice([s for s in SITES if s not in (zone, other_zone)]) for _ in range(players + 1)]
        script = Script(rng, shift)
        markable = [p for p in range(1, players + 1) if p != player]
        if script.landing(pokes, player, view, zone, other_zone, taken, [], markable) is None:
            continue
        pokes[G["player_landing_site"] + shift] = b"".join(word(s) for s in taken + [0] * (5 - len(taken)))
        script.finish(pokes)
        astronef = int.from_bytes(pokes[G["player_astronef"] + shift][2 * player:2 * player + 2], "big")
        yield [astronef, G["player_turrets"] + 6 * player + shift], pokes
