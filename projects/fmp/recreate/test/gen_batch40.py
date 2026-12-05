"""Case generators for batch 40: the view's animations and looks (each swap scheduled as in batch 38).

Every case predicts how many swaps the original makes -- a scheduled store the run never reaches fails it -- and
stays within 8 stores a run (os.h's OS_SCHED_MAX).
"""
from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from gen_batch33 import MAP, TERRAIN_TILES, VIEW_ROW, _tile_bank
from gen_batch38 import SELECT_POLL_PC, STATUS_PANEL_SHOWN, _flip
from gen_batch39 import _board
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import BOARD_COLS, BOARD_ROWS, G, word

STEPS, PATH_END = 0x54000, 32000
STEP_XS, STEP_YS = STEPS, STEPS + 0x100
TERRAIN_KEY_UP_WAIT_PC = 0x15e94
PANEL_Y, MOUSE_X, TIMER_EVENT = 0x2ad46, 0x2a1ac, 0x2ae34
MAX_COL, MAX_ROW = BOARD_COLS - 9, BOARD_ROWS - 11    # a view's first column and row that keep it on the board
SCANCODE_RETURN = 0x1c
LOOK_TILES = 80                              # show_hex_terrain: a bank holding every terrain class's sprite
CLASS_TERRAINS = (1, 0, 9, 47, 39, 3)        # a terrain value of each class 0-4 (TERRAIN_CLASSES), and another


def _press(rng, shift, pokes):
    """a mouse button or a key down or not, the current player a computer or not; True when that cuts an
    animation short (a press while a computer plays)"""
    buttons, key = rng.choice((0, 0, 1)), rng.choice((0, 0, 0x39))
    kinds = [rng.choice((0, 0, 2)) for _ in range(5)]   # each player's own: the current one's is what counts
    pokes[MOUSE_BUTTONS + shift], pokes[LAST_KEY + shift] = bytes([buttons]), bytes([key])
    pokes[G["player_is_computer"] + shift] = b"".join(word(kind) for kind in kinds)
    current = int.from_bytes(pokes[G["current_player"] + shift], "big")
    return bool(buttons or key) and bool(kinds[current])


# poison=False: draw_terrain saves SCREEN_BACK_PTR and writes it back (batch 33)
@case("scroll_view_to", count=30, poison=False, max_insns=400_000_000)
def scroll_view_to(rng, shift):
    """up to seven hexes along either axis, or none; cut short by a press while a computer plays"""
    while True:
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        col, row = rng.randrange(0, MAX_COL + 1), rng.randrange(0, MAX_ROW + 1)
        to_col = min(max(col + rng.choice((0, rng.randint(-7, 7))), 0), MAX_COL)
        to_row = min(max(row + rng.choice((0, rng.randint(-7, 7))), 0), MAX_ROW)
        distance = max(abs(to_col - col), abs(to_row - row))
        stopped = _press(rng, shift, pokes)
        _flip(rng, shift, pokes, swaps=min(distance, 1) if stopped else distance)
        yield [col, row, to_col, to_row], pokes


@case("animate_path", count=30, poison=False, max_insns=400_000_000)
def animate_path(rng, shift):
    """up to four steps (two frames each), an empty path; cut short by a press while a computer plays, when
    skippable"""
    while True:
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        pokes[VIEW_ROW + shift] = word(rng.randrange(0, MAX_ROW + 1)) + word(rng.randrange(0, MAX_COL + 1))
        steps = rng.choice((0, 1, 2, 3, 4))
        xs = [rng.choice((-32, -16, 0, 16, 32, rng.randrange(-40, 41))) for _ in range(steps)]
        ys = [rng.choice((-24, -12, 0, 12, 24, rng.randrange(-30, 31))) for _ in range(steps)]
        pokes[STEP_XS] = b"".join(word(v) for v in xs + [PATH_END])
        pokes[STEP_YS] = b"".join(word(v) for v in ys + [rng.randrange(1 << 16)])
        skippable = rng.choice((0, 1))
        stopped = _press(rng, shift, pokes) and skippable
        _flip(rng, shift, pokes, swaps=min(steps, 1) if stopped else 2 * steps)
        yield [rng.randrange(0, 300), rng.randrange(0, 180), rng.randrange(1, 85), rng.choice((0, 1)), STEP_XS, STEP_YS, skippable], pokes


@case("show_hex_terrain", count=30, poison=False, max_insns=200_000_000)
def show_hex_terrain(rng, shift):
    """the key down at the start (released after a few polls) or not; two swaps (the window, the redraw)"""
    while True:
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        pokes[VIEW_ROW + shift] = word(rng.randrange(0, MAX_ROW + 1)) + word(rng.randrange(0, MAX_COL + 1))
        pokes[TERRAIN_TILES] = _tile_bank(rng, LOOK_TILES, 1)   # the terrain classes' sprites reach index 75
        col, row = rng.randrange(0, BOARD_COLS), rng.randrange(0, BOARD_ROWS)
        board = bytearray(pokes[MAP])
        board[col * BOARD_ROWS + row] = rng.choice(CLASS_TERRAINS)
        pokes[MAP] = bytes(board)
        held = rng.random() < 0.6
        pokes[LAST_KEY + shift] = bytes([rng.choice((0x39, 0x1c)) if held else 0])
        release = [{"pc": TERRAIN_KEY_UP_WAIT_PC + shift, "nth": rng.choice((1, 1, 2, 4)), "addr": LAST_KEY + shift, "width": 1, "value": 0}]
        _flip(rng, shift, pokes, swaps=2, schedule=release if held else ())
        pokes["wait_sites"] = sorted(set(pokes["wait_sites"]) | {TERRAIN_KEY_UP_WAIT_PC + shift})
        yield [col, row], pokes


@case("look_at_board", count=30, poison=False, max_insns=200_000_000)
def look_at_board(rng, shift):
    """ended at once by a key (Return or another), a press (on the panel's done button or elsewhere) or the turn
    timer; the panel at or right of LOOK_PANEL_MAX_X; two swaps (the look, the redraw)"""
    while True:
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        pokes[STATUS_PANEL_SHOWN + shift] = word(1)
        pokes[VIEW_ROW + shift] = word(rng.randrange(0, MAX_ROW + 1)) + word(rng.randrange(0, MAX_COL + 1))
        panel_x = rng.choice((rng.randrange(0, 200), 256, 257, 300))
        panel_y = rng.randrange(0, 60)
        pokes[PANEL_Y + shift] = word(panel_y) + word(panel_x)
        end = rng.choice(("key", "key", "press", "press", "timer"))
        key = rng.choice((SCANCODE_RETURN, 0x39)) if end == "key" else 0
        buttons = rng.randrange(1, 3) if end == "press" else 0
        timer = rng.choice((2, 1)) if end == "timer" else 0
        x, y = min(panel_x, 256), panel_y        # somewhere about the panel, its done button now and then
        pokes[MOUSE_X + shift] = word(x + rng.randrange(-10, 70)) + word(y + rng.randrange(-10, 40))
        # the input there from the start, or arriving at a later pass's poll (the passes before it idle) -- host only:
        # on target the C's polls are its own reads, so nothing arrives at poll_select_input's site to fire a store
        late = 0 if shift else rng.choice((0, 0, 1, 3))
        stores = [(LAST_KEY, 1, key), (MOUSE_BUTTONS, 1, buttons), (TIMER_EVENT, 2, timer)]
        pokes[LAST_KEY + shift], pokes[MOUSE_BUTTONS + shift] = bytes([0 if late else key]), bytes([0 if late else buttons])
        pokes[TIMER_EVENT + shift] = word(0 if late else timer or rng.choice((0, 0, 2)))
        schedule = [{"pc": SELECT_POLL_PC + shift, "nth": late, "addr": addr + shift, "width": width, "value": value}
                    for addr, width, value in stores if late and value]
        _flip(rng, shift, pokes, schedule=schedule, ticking=True, polled=True)
        yield [], pokes
