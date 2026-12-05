"""Case generators for batch 38: swap_screens and its callers.

swap_screens is `trap #5`; the handler (install_swap_trap puts it in the vector at TRAP5_VECTOR as the game
starts) swaps the screens and spins until the VBL moves FRCLOCK, so each case puts the handler in the vector
and schedules (cases.SCHEDULE) one store into FRCLOCK's low byte per swap, at the handler's re-read of it,
after a few idle polls now and then.
"""
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch12 import _noise
from gen_batch23 import _scene
from gen_batch24 import ASTRONEFS_OWNED, BANKS, OWNED_SLOTS, PANEL_BUTTONS, POINTS, TIMER, TURN_NUMBER
from gen_batch16 import BANK
from gen_batch31 import BUFFER as OVERVIEW_BUFFER, PAK_SCREEN_BUFFER
from gen_batch33 import MAP, MAP_CURRENT, VIEW_ROW, _own_banks, _pontoons_in_view, _realistic, _terrain
from gen_misc import LAST_KEY, MINIMAP, MOUSE_BUTTONS, TIDE
from world import BOARD_COLS, BOARD_ROWS, UNIT_TABLE, long, word

TRAP5_VECTOR, SWAP_HANDLER, SWAP_VBL_WAIT_PC = 0x94, 0x26a7e, 0x26ad2
FRCLOCK = 0x466
SCREEN_FRONT, SCREEN_BACK, FRONT = 0x2ab48, 0x2ab70, 0xd8000      # the front screen, clear of the other scratch areas
STATUS_PANEL_SHOWN, PANEL_Y = 0x2abd6, 0x2ad46   # PANEL_Y, then PANEL_X
SWAP_WAIT_FLAG = 0x2a25c
SELECT_POLL_PC = 0x194ea                          # poll_select_input's first read (gen_batch37's)


def _flip(rng, shift, pokes, swaps=1, schedule=(), ticking=False, polled=False):
    """the handler in the trap #5 vector, FRCLOCK, and the VBL moving it (its low byte, one more each swap, so
    under 256 swaps) after a few idle polls; `schedule` the case's other stores. `ticking`: one repeating kit entry
    (OS_SCHED_EVERY) moves FRCLOCK at every arrival instead, so any number of swaps costs one store -- the swap
    count is still pinned, by the per-site arrival comparison. `polled`: poll_select_input's site declared too, for a
    routine that polls it through select_poll with nothing scheduled there (show_player_banner)"""
    clock = rng.randrange(1 << 32)
    entries, arrivals = list(schedule), 0
    if ticking:
        entries.append({"pc": SWAP_VBL_WAIT_PC + shift, "nth": 1, "addr": FRCLOCK, "width": 4, "value": 1, "every": True})
    for n in range(0 if ticking else swaps):
        arrivals += rng.choice((1, 1, 2, 5))
        entries.append({"pc": SWAP_VBL_WAIT_PC + shift, "nth": arrivals, "addr": FRCLOCK + 3, "width": 1, "value": (clock + n + 1) & 0xff})
    pokes.update({TRAP5_VECTOR: long(SWAP_HANDLER + shift), FRCLOCK: long(clock), SWAP_WAIT_FLAG + shift: word(rng.randrange(1 << 16)) * 2,
                  SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000),
                  SCHEDULE: entries, WAIT_SITES: sorted({e["pc"] for e in entries} | ({SELECT_POLL_PC + shift} if polled else set()))})
    return pokes


@case("swap_screens", count=30, poison=False)
def swap_screens(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        _flip(rng, shift, pokes)
        for pointer in (SCREEN_FRONT, SCREEN_BACK):   # any pointers: only swapped, and the new front's bytes to the Shifter
            pokes[pointer + shift] = long(rng.choice((FRONT, rng.randrange(1 << 32))))
        yield [], pokes


@case("swap_screens_trap5", count=30, poison=False)
def swap_screens_trap5(rng, shift):
    """the trap #5 handler entered as the exception it is, on swap_screens' scenes"""
    yield from swap_screens(rng, shift)


def board_scene(rng, shift):
    """_scene plus what redraw_board draws: the terrain, a realistic unit table, a view with pontoons in it, and the
    status panel shown or not (batch 115's save_game_dialog ends in redraw_board too)"""
    _, pokes = _scene(rng, shift)
    pokes.update(_terrain(rng, shift))
    table = bytearray(pokes[UNIT_TABLE])
    _realistic(table)
    pokes[UNIT_TABLE] = bytes(table)
    first_col, first_row = rng.randrange(0, BOARD_COLS - 8), rng.randrange(0, BOARD_ROWS - 10)
    _pontoons_in_view(rng, pokes, first_col, first_row)
    pokes.update({**_own_banks(rng, shift), MAP_CURRENT + shift: long(MAP), VIEW_ROW + shift: word(first_row) + word(first_col)})
    shown = rng.random() < 0.5               # the status panel too, as batch 24 draws it
    pokes[STATUS_PANEL_SHOWN + shift] = word(rng.choice((1, 0x100)) if shown else 0)
    if shown:
        pokes.update({pointer + shift: long(BANK) for pointer in BANKS})
        pokes.update({PANEL_BUTTONS + shift: word(rng.choice((0, 1, 2, 3))),
                      ASTRONEFS_OWNED + shift: b"".join(word(rng.choice((0, 1, 2, 3, 4))) for _ in range(5)),
                      OWNED_SLOTS + shift: b"".join(word(rng.randrange(1, 5)) for _ in range(25)),
                      TIMER + shift: b"".join(word(rng.randrange(10)) for _ in range(4)),
                      TURN_NUMBER + shift: word(rng.randrange(1, 26)),
                      PANEL_Y + shift: word(rng.randrange(0, 60)) + word(rng.randrange(0, 200))})
        for address in POINTS:
            pokes[address + shift] = word(rng.randrange(0, 6))
    return pokes


# poison=False: draw_terrain saves SCREEN_BACK_PTR and writes it back (batch 33)
@case("redraw_board", count=20, poison=False, max_insns=120_000_000)
def redraw_board(rng, shift):
    while True:
        pokes = board_scene(rng, shift)
        _flip(rng, shift, pokes)
        yield [], pokes


@case("show_player_banner", count=30, poison=False, max_insns=20_000_000)
def show_player_banner(rng, shift):
    """a press already down ends it at the first poll, else it waits out its 50 VBLs"""
    while True:
        _, pokes = _scene(rng, shift)
        pokes[MOUSE_BUTTONS + shift] = bytes([rng.choice((0, 0, 0, 1, 2))])
        pokes[LAST_KEY + shift] = bytes([rng.choice((0, 0, 0x1c, 0x0f, 0x39))])
        _flip(rng, shift, pokes, polled=True)
        yield [], pokes


@case("show_round_banner", count=30, poison=False, max_insns=20_000_000)
def show_round_banner(rng, shift):
    """turns 1..25 as the game plays them, and past 99 or negative, where the quotient is no decimal digit"""
    while True:
        _, pokes = _scene(rng, shift)
        pokes[TURN_NUMBER + shift] = word(rng.choice((rng.randrange(1, 26), rng.randrange(1, 26), 0, 99, 100, 1234, -7)))
        _flip(rng, shift, pokes)
        yield [], pokes


# poison=False: draw_overview saves SCREEN_BACK_PTR and writes it back (batch 31)
@case("computer_view_update", count=6, poison=False, max_insns=100_000_000)
def computer_view_update(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        for pointer in (0x2b110, 0x2b1bc, 0x2b122):  # draw_overview's banks, as batch 31
            pokes[pointer + shift] = pokes[0x2b108 + shift]
        pokes.update({PAK_SCREEN_BUFFER + shift: long(OVERVIEW_BUFFER), OVERVIEW_BUFFER: _noise(rng, 32000),
                      MINIMAP + shift: word(rng.randrange(3)), TIDE + shift: word(rng.choice((0, 1, 2)))})
        _flip(rng, shift, pokes)
        yield [], pokes
