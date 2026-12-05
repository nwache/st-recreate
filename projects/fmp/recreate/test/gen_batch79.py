"""Case generators for batch 79: computer_take_off, every astronef of the current player's taking off (batch 77's
astronef_take_off), each after the view centres on it and the board is redrawn.

The current player owns exactly one astronef (any other owner's is left alone): a take-off is 52 swaps and the
redraw one more, so two would pass OS_SCHED_MAX. Batch 77's scene, sound state and sample-wait store.
"""
from recreate_kit.batch.cases import case
from gen_batch77 import FRAMES_PER_STEP, TAKE_OFF_PATH_STEPS, TAKE_OFF_SAMPLE_WAIT_PC, _take_off_scene
from gen_batch38 import _flip
from gen_batch60 import SAMPLE_PLAYING
from gen_batch62 import _set
from world import ASTRONEF, ASTRONEF_UNITS, G, OWNER, RECORD, TYPE, UNIT_TABLE, UNITS


@case("computer_take_off", count=8, poison=False, max_insns=600_000_000)
def computer_take_off(rng, shift):
    """one astronef of the current player's (and maybe others' too), anywhere in unit order"""
    while True:
        pokes = _take_off_scene(rng, shift)
        player = pokes[G["current_player"] + shift][1]
        table = pokes[UNIT_TABLE]
        for unit in range(1, UNITS):                 # no astronef the player owns, but the one chosen below
            if table[unit * RECORD + TYPE] == ASTRONEF and table[unit * RECORD + OWNER] == player:
                _set(pokes, unit, OWNER, [(player % 4) + 1])
        chosen = rng.choice(ASTRONEF_UNITS)            # its type too: world.py randomizes unit 84's now and then
        _set(pokes, chosen, TYPE, [ASTRONEF])
        _set(pokes, chosen, OWNER, [player])
        if rng.random() < 0.5:                       # record 85, past the walk: an astronef of the player's left alone
            _set(pokes, UNITS, TYPE, [ASTRONEF])
            _set(pokes, UNITS, OWNER, [player])
        clear = {"pc": TAKE_OFF_SAMPLE_WAIT_PC + shift, "nth": 1 + rng.choice((0, 1, 3)), "addr": SAMPLE_PLAYING + shift,
                 "width": 2, "value": 0}
        _flip(rng, shift, pokes, swaps=1 + TAKE_OFF_PATH_STEPS * FRAMES_PER_STEP, schedule=[clear])
        yield [], pokes
