"""Case generators for batch 77: astronef_take_off on batch 40's animate_path scene (batch 39's board), with batch
60's sound state.

The astronef is a slot's own (unit 0x50 + slot, its turrets the world's); the hold's ore and the tallies random. The
first take-off sound starts a sample (SAMPLE_PLAYING 1), which the original waits out: the case schedules
SAMPLE_PLAYING's clearing at that wait after a few polls. The departing marker's path is the program's own, 26 steps
of two frames, a swap each (batch 38). Host only.
"""
from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from gen_batch33 import VIEW_ROW
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch40 import MAX_COL, MAX_ROW
from gen_batch60 import SAMPLE_PLAYING, _state as _sound
from gen_misc import MOUSE_BUTTONS
from world import ASTRONEF_UNITS, G, RECORD, UNIT_TABLE, word

TAKE_OFF_SAMPLE_WAIT_PC = 0x13dfc
TAKE_OFF_PATH_STEPS, FRAMES_PER_STEP = 26, 2
ORE_ABOARD = 0x2aefa


def _take_off_scene(rng, shift):
    """the scene, the sound state, the tallies, and a press while a computer plays now and then"""
    _, pokes = _scene(rng, shift)
    _board(rng, shift, pokes)
    pokes.update(_sound(rng, shift))
    pokes[VIEW_ROW + shift] = word(rng.randrange(0, MAX_ROW + 1)) + word(rng.randrange(0, MAX_COL + 1))
    for table in (ORE_ABOARD, G["player_ore_aboard"], G["player_units_aboard"]):   # five words: ORE_ABOARD's sixth
        pokes[table + shift] = b"".join(word(rng.randrange(0, 30)) for _ in range(5))   # is the terrain bank's pointer
    if rng.random() < 0.4:                        # a press while a computer plays: the departure is not skippable
        player = pokes[G["current_player"] + shift][1]
        kinds = bytearray(pokes[G["player_is_computer"] + shift])
        kinds[2 * player:2 * player + 2] = word(1)
        pokes.update({G["player_is_computer"] + shift: bytes(kinds), MOUSE_BUTTONS + shift: bytes([1])})
    return pokes


@case("astronef_take_off", count=10, poison=False, max_insns=400_000_000)
def astronef_take_off(rng, shift):
    while True:
        pokes = _take_off_scene(rng, shift)
        astronef = rng.choice(ASTRONEF_UNITS)
        clear = {"pc": TAKE_OFF_SAMPLE_WAIT_PC + shift, "nth": 1 + rng.choice((0, 1, 3)), "addr": SAMPLE_PLAYING + shift,
                 "width": 2, "value": 0}
        _flip(rng, shift, pokes, swaps=TAKE_OFF_PATH_STEPS * FRAMES_PER_STEP, schedule=[clear])
        yield [UNIT_TABLE + astronef * RECORD], pokes
