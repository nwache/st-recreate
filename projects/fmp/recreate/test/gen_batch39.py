"""Case generators for batch 39: more of swap_screens' callers (each swap scheduled as in batch 38)."""
from pathlib import Path

import harness
from recreate_kit.batch.cases import case
from gen_batch3 import PLAYER_VIEW_STATE, TIMER
from gen_batch12 import _noise
from gen_batch16 import BANK, _bank
from gen_batch22 import ASTRONEF_CHOSEN, PANEL_FRAME_SPRITES
from gen_batch23 import _scene
from gen_batch24 import ASTRONEFS_OWNED, BANKS, OWNED_SLOTS, PANEL_BUTTONS, POINTS, TURN_NUMBER
from gen_batch31 import PAK_SCREEN_BUFFER
from gen_batch33 import MAP, MAP_CURRENT, VIEW_ROW, _own_banks, _realistic, _terrain
from gen_batch38 import STATUS_PANEL_SHOWN, _flip
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import BOARD_COLS, BOARD_ROWS, COL, FLAGS, G, HEX_FLAGS, RECORD, ROW, UNIT_MAP, UNIT_TABLE, long, word

BIN = Path(__file__).resolve().parents[2] / "bin"
PLAYER_VIEW_RECORD = 24
SHUTTER_SPRITES = 0x2b1b4
MENU_SPRITES, KEYBOARD_REMAP = 0x2ae4c, 0x2a18e
PAK_BUFFER = 0xa0000
FREE, REBUILDABLE, DESTROYED, HEX_OFF_BOARD = 0x02, 0x20, 0x10, 0x4000
PLAYER_BITS = (0x10, 0x20, 0x40, 0x80)    # the players' hex-flag bits (the player's own leaves the hex clear)
BUTTONS_UP_WAIT_PC, BUTTONS_DOWN_WAIT_PC = 0x1ec86, 0x1ec8e
TEXT = 0x50000


def _board(rng, shift, pokes):
    """what redraw_board draws (batch 33's terrain and units), the status panel half the time (batch 24)"""
    pokes.update(_terrain(rng, shift))
    table = bytearray(pokes[UNIT_TABLE])
    _realistic(table)
    pokes[UNIT_TABLE] = bytes(table)
    pokes.update({**_own_banks(rng, shift), MAP_CURRENT + shift: long(MAP)})
    shown = rng.random() < 0.5
    pokes[STATUS_PANEL_SHOWN + shift] = word(1 if shown else 0)
    pokes.update({pointer + shift: long(BANK) for pointer in BANKS})
    pokes.update({PANEL_BUTTONS + shift: word(rng.choice((0, 1, 2, 3))),
                  ASTRONEFS_OWNED + shift: b"".join(word(rng.choice((0, 1, 2, 3, 4))) for _ in range(5)),
                  OWNED_SLOTS + shift: b"".join(word(rng.randrange(1, 5)) for _ in range(25)),
                  TIMER + 4 + shift: b"".join(word(rng.randrange(10)) for _ in range(4))})
    for address in POINTS:
        pokes[address + shift] = word(rng.randrange(0, 6))


def _view(rng):
    """a view state record as save_player_state leaves it: the panel's x and y, six words, the panel rows, the
    view's column and row (both on the board)"""
    words = [rng.randrange(0, 200), rng.randrange(0, 60)] + [rng.randrange(0, 4) for _ in range(5)] + [rng.randrange(0, 4)]
    words += [rng.randrange(0, 4), rng.randrange(0, BOARD_COLS - 8), rng.randrange(0, BOARD_ROWS - 10), 0]
    return b"".join(word(w) for w in words)


# poison=False: draw_terrain saves SCREEN_BACK_PTR and writes it back (batch 33)
@case("begin_player_turn", count=10, poison=False, max_insns=300_000_000)
def begin_player_turn(rng, shift):
    """three swaps (the board, the banner, the board again); the last turn for a human or a computer"""
    while True:
        state, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        pokes[PLAYER_VIEW_STATE + shift] = b"".join(_view(rng) for _ in range(5))
        pokes[TURN_NUMBER + shift] = word(rng.choice((25, 25, rng.randrange(1, 26))))
        pokes[G["player_is_computer"] + shift] = b"".join(word(rng.choice((0, 0, 1, 3))) for _ in range(5))
        pokes[TIMER + 6 + shift] = word(rng.choice((1, 2, 3, 5)))
        pokes[MOUSE_BUTTONS + shift] = bytes([rng.choice((0, 0, 1))])   # the banner cut short, or its 50 VBLs
        pokes[LAST_KEY + shift] = b"\0"
        _flip(rng, shift, pokes, swaps=3, polled=True)
        yield [rng.randrange(1, state.num_players + 1)], pokes


@case("draw_scores", count=30, poison=False, max_insns=20_000_000)
def draw_scores(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        pokes[G["game_over"] + shift] = word(rng.choice((0, 0, 1)))
        for address in (G["player_units_aboard"], G["player_ore_aboard"], G["ore_aboard"]):
            pokes[address + shift] = b"".join(word(rng.randrange(-5, 40)) for _ in range(6))
        _flip(rng, shift, pokes)
        yield [], pokes


@case("ai_rebuild_turrets", count=40, poison=False, max_insns=200_000_000)
def ai_rebuild_turrets(rng, shift):
    """the player's turrets awaiting rebuilding or not, some in another player's zone, points for none, one or
    all; nothing rebuilt means no redraw (and no swap)"""
    while True:
        state, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        table, flags, units = bytearray(pokes[UNIT_TABLE]), bytearray(pokes[HEX_FLAGS]), bytearray(pokes[UNIT_MAP])
        player = state.current_player
        first = state.turrets[player][0]
        free = [r for r in range(BOARD_ROWS - 1) if not units[r]]
        if free and rng.random() < 0.3:          # a turret on column 0, the last column the `col >= 0` test accepts
            units[table[first * RECORD + COL] * BOARD_ROWS + table[first * RECORD + ROW]] = 0
            table[first * RECORD + COL], table[first * RECORD + ROW] = 0, rng.choice(free)
            units[table[first * RECORD + ROW]] = first
        others = 0xf0 & ~PLAYER_BITS[player - 1]   # world's other_players_bits
        eligible = False
        for turret in state.turrets[player]:
            table[turret * RECORD + FLAGS] = rng.choice((REBUILDABLE | DESTROYED, REBUILDABLE | DESTROYED, DESTROYED, FREE))
            hx = (table[turret * RECORD + COL] * BOARD_ROWS + table[turret * RECORD + ROW]) * 2 + 1
            flags[hx] = (flags[hx] & 0x0f) | (rng.choice(PLAYER_BITS) if rng.random() < 0.4 else 0)   # in a zone (maybe its own) or not
            hex_word = flags[hx - 1] << 8 | flags[hx]
            eligible |= bool(table[turret * RECORD + FLAGS] & REBUILDABLE) and not hex_word & (others | HEX_OFF_BOARD)
        pokes[UNIT_TABLE], pokes[HEX_FLAGS], pokes[UNIT_MAP] = bytes(table), bytes(flags), bytes(units)
        points = rng.choice((0, 1, 2, 3, 4, 6, 15))
        pokes[G["action_points"] + shift] = word(points)
        rebuilt = eligible and points >= 2
        pokes[VIEW_ROW + shift] = word(rng.randrange(0, BOARD_ROWS - 10)) + word(rng.randrange(0, BOARD_COLS - 8))
        _flip(rng, shift, pokes, swaps=1 if rebuilt else 0)
        yield [], pokes


@case("show_message_wait", count=40, poison=False, max_insns=20_000_000)
def show_message_wait(rng, shift):
    """a button down at the start or not; released, then pressed (each after a few idle polls)"""
    while True:
        _, pokes = _scene(rng, shift)
        pokes[TEXT] = bytes(rng.randrange(0x20, 0x7f) for _ in range(rng.randrange(0, 20))) + b"\0"
        held = rng.random() < 0.6
        down = rng.randrange(1, 4)
        pokes[MOUSE_BUTTONS + shift] = bytes([down if held else 0])
        waits = [{"pc": BUTTONS_DOWN_WAIT_PC + shift, "nth": rng.choice((1, 1, 2, 4)), "addr": MOUSE_BUTTONS + shift, "width": 1, "value": down}]
        if held:
            waits.append({"pc": BUTTONS_UP_WAIT_PC + shift, "nth": rng.choice((1, 1, 2, 4)), "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0})
        _flip(rng, shift, pokes, schedule=waits)
        pokes["wait_sites"] = sorted(set(pokes["wait_sites"]) | {BUTTONS_UP_WAIT_PC + shift, BUTTONS_DOWN_WAIT_PC + shift})
        yield [TEXT], pokes


@case("draw_main_menu", count=6, poison=False, max_insns=80_000_000)
def draw_main_menu(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        staged, _ = harness.stage_files([("ecran1.pak", (BIN / "ECRAN1.PAK").read_bytes())])   # the name as the program spells it
        pokes.update(staged)
        pokes.update({PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER), PAK_BUFFER: _noise(rng, 64),
                      MENU_SPRITES + shift: long(BANK), BANK: _bank(rng), KEYBOARD_REMAP + shift: bytes([rng.choice((0, 1))])})
        _flip(rng, shift, pokes)
        yield [], pokes


def _shutter(rng, shift):
    _, pokes = _scene(rng, shift)
    pokes.update({PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER), PAK_BUFFER: _noise(rng, 32000),
                  SHUTTER_SPRITES + shift: long(BANK), PANEL_FRAME_SPRITES + shift: long(BANK),
                  ASTRONEF_CHOSEN + shift: b"".join(word(rng.choice((0, 1, 1, 2))) for _ in range(5))})
    _flip(rng, shift, pokes)
    return pokes


@case("animate_shutter_players", count=30, poison=False, max_insns=10_000_000)
def animate_shutter_players(rng, shift):
    while True:
        yield [rng.choice((0, rng.randrange(0, 121), 120, -8))], _shutter(rng, shift)


@case("animate_shutter_astronefs", count=30, poison=False, max_insns=10_000_000)
def animate_shutter_astronefs(rng, shift):
    while True:
        yield [rng.choice((0, rng.randrange(0, 121), 120, -8))], _shutter(rng, shift)
