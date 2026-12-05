"""Case generators for batch 86: the end of the game. Both never return -- halt_reset_computer ends in `bra.s *` -- so
the original's run is diffed when it reaches that hang (catalog `stop`), and the C returns there.

end_of_game: batch 39's board with batch 60's sound state, the game disk (toutspr.pak) and the trophy picture
(astrofin.spr, the program's own) staged. Its waits are scheduled at their re-reads: the fanfare's end, then twice
wait_input_released (a button or a key let go) and a press (a button, or else a key), the second pair after the score
screen. Swaps go through the kit's repeating tick. Host only.
"""
from pathlib import Path

import harness
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch12 import _noise
from gen_batch16 import BANK
from gen_batch23 import _scene
from gen_batch33 import SHOT_SPRITES
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch60 import SAMPLE_PLAYING, _state as _sound
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import G, long, word

BIN = Path(__file__).resolve().parents[2] / "bin"
PAK_SCREEN_BUFFER, PAK_BUFFER = 0x2ab4c, 0xa8000
FANFARE_WAIT_PC = 0x25f32
PRESS_SITES = ((0x25f46, 0x25f4c), (0x25f74, 0x25f7a))   # (button, key) re-reads of the two press loops
INPUT_BUTTONS_PC, INPUT_KEY_PC = 0x1954a, 0x19550        # wait_input_released's two reads


def _store(shift, pc, nth, addr, value, width=1):
    return {"pc": pc + shift, "nth": nth, "addr": addr + shift, "width": width, "value": value}


@case("halt_reset_computer", count=10, poison=False, max_insns=50_000_000)
def halt_reset_computer(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        pokes.update({PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER), PAK_BUFFER: _noise(rng, 32000)})
        _flip(rng, shift, pokes, ticking=True)
        yield [], pokes


def end_script(rng, shift, pokes):
    """end_of_game's inputs on a board scene: the game disk and the trophy picture staged, the picture's buffer, the
    fanfare's end, then twice a release and a press (a button, or else a key). Returns its stores and wait sites."""
    staged, _ = harness.stage_files([("toutspr.pak", _noise(rng, 16)), ("astrofin.spr", (BIN / "ASTROFIN.SPR").read_bytes())])
    pokes.update(staged)
    pokes.update({PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER), PAK_BUFFER: _noise(rng, 32000),
                  SHOT_SPRITES + shift: long(BANK),          # staging sits at 0xC0000, batch 33's shot bank
                  MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
    stores = [_store(shift, FANFARE_WAIT_PC, 1 + rng.choice((0, 1, 3)), SAMPLE_PLAYING, 0, 2)]
    reads = {INPUT_BUTTONS_PC: 0, INPUT_KEY_PC: 0}
    down = None                                       # what the last press left down: MOUSE_BUTTONS or LAST_KEY
    for button_pc, key_pc in PRESS_SITES:
        # wait_input_released: the last press's byte let go after a few reads, then one read of each
        if down == MOUSE_BUTTONS:
            reads[INPUT_BUTTONS_PC] += 1 + rng.choice((0, 1))
            stores.append(_store(shift, INPUT_BUTTONS_PC, reads[INPUT_BUTTONS_PC], MOUSE_BUTTONS, 0))
            reads[INPUT_KEY_PC] += 1
        elif down == LAST_KEY:                        # buttons clear, the key still down: a pass (one read of each) per
            passes = 1 + rng.choice((0, 1))           # key read that sees it, the last one seeing it let go
            reads[INPUT_BUTTONS_PC] += passes
            reads[INPUT_KEY_PC] += passes
            stores.append(_store(shift, INPUT_KEY_PC, reads[INPUT_KEY_PC], LAST_KEY, 0))
        else:
            reads[INPUT_BUTTONS_PC] += 1
            reads[INPUT_KEY_PC] += 1
        nth = 1 + rng.choice((0, 1, 2))               # the press: a button at its read, or a key at its read
        if rng.random() < 0.6:
            stores.append(_store(shift, button_pc, nth, MOUSE_BUTTONS, rng.choice((1, 2))))
            down = MOUSE_BUTTONS
        else:
            stores.append(_store(shift, key_pc, nth, LAST_KEY, rng.choice((0x39, 0x1c, 0x01))))
            down = LAST_KEY
    sites = {FANFARE_WAIT_PC, INPUT_BUTTONS_PC, INPUT_KEY_PC} | {pc for pair in PRESS_SITES for pc in pair}
    return stores, {site + shift for site in sites}


@case("end_of_game", count=16, poison=False, max_insns=600_000_000)
def end_of_game(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        pokes.update(_sound(rng, shift))
        pokes[G["game_over"] + shift] = word(rng.choice((0, 1)))
        stores, sites = end_script(rng, shift, pokes)
        _flip(rng, shift, pokes, ticking=True, schedule=stores)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | sites)
        yield [], pokes
