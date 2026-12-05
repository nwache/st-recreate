"""Case generators for batch 33: draw_unit_icon, draw_board_units, draw_terrain, render_view_to_buffer."""
from recreate_kit.batch.cases import case
from gen_batch16 import _bank
from gen_batch23 import _scene
from world import BOARD_COLS, BOARD_ROWS, CARGO, FACING, FLAGS, ORE_FIRST, PONTOON_MAP, RECORD, SLOT, TYPE, UNIT_MAP, UNIT_TABLE, UNITS, long, word

LOADED_BARGE_BANK, SCREEN = 0x2b110, 0x80000


SHOT_BANK, LOADED_BANK, SHOT_SPRITES = 0xc0000, 0xc8000, 0x2b114


def _own_banks(rng, shift):
    """the loaded barge's and the shot sprites' banks apart from _scene's shared one, so a swapped bank shows"""
    return {LOADED_BARGE_BANK + shift: long(LOADED_BANK), LOADED_BANK: _bank(rng),
            SHOT_SPRITES + shift: long(SHOT_BANK), SHOT_BANK: _bank(rng)}


def _pontoons_in_view(rng, pokes, first_col, first_row):
    """pontoon-map entries inside the 9x10 view (world() seeds one, anywhere on the board), some under a unit"""
    pontoons = bytearray(pokes[PONTOON_MAP])
    for _ in range(rng.randrange(1, 6)):
        pontoons[(first_col + rng.randrange(9)) * BOARD_ROWS + first_row + rng.randrange(10)] = rng.randrange(1, UNITS)
    pokes[PONTOON_MAP] = bytes(pontoons)


@case("draw_unit_icon", count=300, max_insns=4_000_000)
def draw_unit_icon(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes.update(_own_banks(rng, shift))
        unit = rng.randrange(1, UNITS)
        if rng.random() < 0.1:
            unit = rng.randrange(ORE_FIRST, ORE_FIRST + 16)
        else:                                    # every type, facing, cargo mix, slot and destroyed flag
            table = bytearray(pokes[UNIT_TABLE])
            record = unit * RECORD
            table[record + TYPE] = rng.randrange(1, 10)
            portable = [u for u in range(1, UNITS) if table[u * RECORD + TYPE] in (1, 2, 3, 8)] or [0]   # what a crab carries
            table[record + FACING] = rng.randrange(8)
            table[record + SLOT] = rng.randrange(0, 5)
            table[record + FLAGS] = rng.choice((0, 0x10, rng.randrange(256)))
            for slot in range(4):
                table[record + CARGO + slot] = rng.choice((0, 0, rng.choice(portable), rng.randrange(ORE_FIRST, ORE_FIRST + 16), ORE_FIRST))
            pokes[UNIT_TABLE] = bytes(table)
        yield [unit, rng.randrange(-20, 300), rng.randrange(-20, 190), SCREEN], pokes


def _realistic(table):
    """facings 0-7, and a crab's cargo only what a crab carries (else its sprite number runs past the test bank)"""
    portable = {u for u in range(1, UNITS) if table[u * RECORD + TYPE] in (1, 2, 3, 8)}
    for unit in range(1, UNITS):
        record = unit * RECORD
        table[record + FACING] &= 7
        if table[record + TYPE] == 5:
            for slot in range(4):
                cargo = table[record + CARGO + slot]
                if cargo < ORE_FIRST and cargo not in portable:
                    table[record + CARGO + slot] = 0


# poison=False: the pass inverts the map pointers it reads, a wild address on the host; draw_unit_icon's own
# cases keep the pass for everything per unit
@case("draw_board_units", count=60, poison=False, max_insns=60_000_000)
def draw_board_units(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes.update(_own_banks(rng, shift))
        first_col, first_row = rng.randrange(0, BOARD_COLS - 8), rng.randrange(0, BOARD_ROWS - 10)
        _pontoons_in_view(rng, pokes, first_col, first_row)
        units = bytearray(pokes[UNIT_MAP])
        for _ in range(rng.randrange(0, 4)):     # a barge's tail hex (drawn only from its head), an astronef: in view
            hex_ = (first_col + rng.randrange(9)) * BOARD_ROWS + first_row + rng.randrange(10)
            units[hex_] = rng.choice((rng.randrange(0x31, 0x35), rng.randrange(0x51, 0x55)))
        pokes[UNIT_MAP] = bytes(units)
        table = bytearray(pokes[UNIT_TABLE])
        _realistic(table)
        pokes[UNIT_TABLE] = bytes(table)
        yield [first_col, first_row], pokes


TERRAIN_BANK, TERRAIN_TILES, OVERLAY_BANK, HEX_OVERLAY_BANK, HEX_OVERLAY_ON = 0x2af04, 0xb0000, 0xb8000, 0x2ab56, 0x2acb4
PAK_SCREEN_BUFFER, BUFFER, MAP, MAP_CURRENT, VIEW_ROW = 0x2ab4c, 0xa0000, 0x68000, 0x2ab60, 0x2ab6c
TERRAIN_KINDS = 8


def _tile_bank(rng, tiles, groups):
    """`tiles` tiles of `groups` groups by 32 rows, with draw_sprite's header (the clipped edge hexes take it)"""
    offsets, data = [], b""
    for _ in range(tiles):
        offsets.append(tiles * 4 + len(data))
        data += bytes((groups, 32)) + bytes(rng.choice((0, 0xff, rng.randrange(256))) for _ in range(groups * 32 * 8))
    return b"".join(long(o) for o in offsets) + data


def _terrain(rng, shift):
    return {TERRAIN_BANK + shift: long(TERRAIN_TILES), TERRAIN_TILES: _tile_bank(rng, TERRAIN_KINDS, 2),
            OVERLAY_BANK: _tile_bank(rng, 1, 1), HEX_OVERLAY_BANK + shift: long(OVERLAY_BANK),
            HEX_OVERLAY_ON + shift: word(rng.choice((0, 0, 1, 0x100))), PAK_SCREEN_BUFFER + shift: long(BUFFER),
            BUFFER: bytes(rng.randrange(256) for _ in range(32000)),
            MAP: bytes(rng.randrange(TERRAIN_KINDS) for _ in range(BOARD_COLS * BOARD_ROWS))}


# poison=False: it saves SCREEN_BACK_PTR and writes it back, which the pass inverts (as draw_overview, batch 31)
@case("draw_terrain", count=40, poison=False, max_insns=40_000_000)
def draw_terrain(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes.update(_terrain(rng, shift))
        yield [MAP, rng.randrange(0, BOARD_COLS - 8), rng.randrange(0, BOARD_ROWS - 10), rng.choice((1, 1, 1, 0))], pokes


# poison=False: as draw_terrain and draw_board_units
@case("render_view_to_buffer", count=30, poison=False, max_insns=80_000_000)
def render_view_to_buffer(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes.update(_terrain(rng, shift))
        table = bytearray(pokes[UNIT_TABLE])
        _realistic(table)
        pokes[UNIT_TABLE] = bytes(table)
        first_col, first_row = rng.randrange(0, BOARD_COLS - 8), rng.randrange(0, BOARD_ROWS - 10)
        _pontoons_in_view(rng, pokes, first_col, first_row)
        pokes.update({**_own_banks(rng, shift), MAP_CURRENT + shift: long(MAP), VIEW_ROW + shift: word(first_row) + word(first_col)})
        yield [], pokes
