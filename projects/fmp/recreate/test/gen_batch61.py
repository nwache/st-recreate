"""Case generators for batch 61: the first callers of the sound effects -- the step sound, the tide banner, the
shot animation.

The board is batch 38's redraw_board scene; the sound side is batch 60's (no sample playing, no poison pass: a
flipped SAMPLE_PLAYING would hang the original), except play_move_sound's skip, which sees the step sound playing.
"""
from itertools import count

from recreate_kit.batch.cases import case
from gen_batch12 import _noise
from gen_batch23 import _scene
from gen_batch24 import ASTRONEFS_OWNED, BANKS, OWNED_SLOTS, PANEL_BUTTONS, POINTS, TIMER, TURN_NUMBER
from gen_batch16 import BANK
from gen_batch28 import ORDER_X, ORDER_Y
from gen_batch33 import MAP, MAP_CURRENT, VIEW_ROW, _own_banks, _pontoons_in_view, _realistic, _terrain
from gen_batch38 import FRONT, PANEL_Y, SCREEN_FRONT, STATUS_PANEL_SHOWN, _flip
from gen_batch60 import SAMPLE_CURRENT_ID, SAMPLE_PLAYING, _state as _sound
from world import BOARD_COLS, BOARD_ROWS, HEXES, RECORD, UNIT_TABLE, UNITS, long, word, world

STEP_SFX_ID = 1
SHOT_FRAMES = 12                                  # FIRE_TIMER_START: one swap a frame
FLASH_SPRITES = 0x2aeee


@case("play_move_sound", count=120, poison=False)
def play_move_sound(rng, shift):
    """hex_holds' cases (batch 7), with the step sound playing (skipped) or nothing playing, its id the step's or
    not. Never another sound playing: play_sample would wait for it in a wait no schedule ends."""
    while True:
        state, pokes = world(rng, shift)
        pokes.update(_sound(rng, shift))
        if rng.random() < 0.3:
            pokes.update({SAMPLE_PLAYING + shift: word(rng.choice((1, 0x100))), SAMPLE_CURRENT_ID + shift: word(STEP_SFX_ID)})
        elif rng.random() < 0.3:
            pokes[SAMPLE_CURRENT_ID + shift] = word(STEP_SFX_ID)
        hx = rng.randrange(HEXES)
        item = rng.choice((state.unit_map[hx], rng.randrange(256), 0x100 + state.unit_map[hx]))
        yield list(divmod(hx, BOARD_ROWS)) + [item], pokes


def _board(rng, shift):
    """redraw_board's scene (batch 38): terrain, a realistic unit table, a view, the status panel up or not"""
    _, pokes = _scene(rng, shift)
    pokes.update(_terrain(rng, shift))
    table = bytearray(pokes[UNIT_TABLE])
    _realistic(table)
    pokes[UNIT_TABLE] = bytes(table)
    first_col, first_row = rng.randrange(0, BOARD_COLS - 8), rng.randrange(0, BOARD_ROWS - 10)
    _pontoons_in_view(rng, pokes, first_col, first_row)
    pokes.update({**_own_banks(rng, shift), MAP_CURRENT + shift: long(MAP), VIEW_ROW + shift: word(first_row) + word(first_col)})
    shown = rng.random() < 0.5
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
    pokes.update(_sound(rng, shift))
    return pokes


@case("draw_tide_banner", count=6, poison=False, max_insns=150_000_000)
def draw_tide_banner(rng, shift):
    """rising or not (each in turn), on the current map; dissolved from the back screen into a noisy front one"""
    risings = (0, 1, 0x100)
    for n in count():
        pokes = _board(rng, shift)
        order = list(range(256))
        rng.shuffle(order)
        pokes.update({SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000 + 320),
                      ORDER_X + shift: bytes(n & 15 for n in order), ORDER_Y + shift: bytes(n >> 4 for n in order)})
        yield [risings[n % len(risings)], MAP], pokes


@case("animate_shot", count=4, poison=False, max_insns=400_000_000)
def animate_shot(rng, shift):
    """a shot anywhere on (or a little off) the screen at a copied unit, the flash frames from the scene's bank"""
    while True:
        pokes = _board(rng, shift)
        table = bytearray(pokes[UNIT_TABLE])
        victim = rng.randrange(1, UNITS) * RECORD     # record 0 the target's copy, as fire_at_target leaves it
        table[:RECORD] = table[victim:victim + RECORD]
        pokes[UNIT_TABLE] = bytes(table)
        pokes[FLASH_SPRITES + shift] = long(BANK)
        _flip(rng, shift, pokes, swaps=SHOT_FRAMES)
        yield [rng.randrange(-16, 320), rng.randrange(-16, 200)], pokes
