"""Case generators for batch 75: astronef_dialog, the take-off question, and ask_take_off, which asks it of a human
only.

A player owning more than one astronef gets choose_owned_astronef: batch 74's cases, with ASTRONEFS_OWNED set. Else
batch 73's opening (a press, left or right -- a right one opens the shutter in 33 frames -- then the release), and
the answer loop, one poll and one swap a pass: a click on "take off" (answer 0, the current one) ends it at once; a
click on "stay" moves there, a release re-arms, a second click there ends it; a click beside them does nothing until
the mouse is moved onto "take off" (a store to MOUSE_X's low byte). Each swap gets its VBL store. Host only.
"""
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch9 import _cursor
from gen_batch12 import _noise
from gen_batch16 import BANK
from gen_batch22 import ASTRONEF_CHOSEN
from gen_batch31 import PAK_SCREEN_BUFFER
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import FRONT, SCREEN_FRONT, _flip
from gen_batch39 import SHUTTER_SPRITES
from gen_batch61 import _board
from gen_batch73 import MOUSE_X, PAK_BUFFER, SHUTTER_FRAMES, _store
from gen_batch74 import choose_owned_astronef as _choose
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import G, long, word

ASTRONEFS_OWNED = 0x2abfe
TAKE_OFF_X, STAY_X, BESIDE_X, ANSWER_Y = 140, 180, 20, 100


def _owned(pokes, shift, player, count):
    owned = bytearray(pokes.get(ASTRONEFS_OWNED + shift, bytes(10)))
    owned[2 * player:2 * player + 2] = word(count)
    pokes[ASTRONEFS_OWNED + shift] = bytes(owned)


def _question(rng, shift):
    """the scene, the question's schedule and its swaps"""
    pokes = _board(rng, shift)
    pokes.update(_cursor(rng, shift))
    player = pokes[G["current_player"] + shift][1]
    _owned(pokes, shift, player, rng.choice((0, 1, 0xffff)))   # a negative count too: the original's test is signed
    x = rng.choice((TAKE_OFF_X, STAY_X, STAY_X, BESIDE_X))
    pokes.update({SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000), PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER),
                  SHUTTER_SPRITES + shift: long(BANK), MOUSE_X + shift: word(x) + word(ANSWER_Y),
                  ASTRONEF_CHOSEN + shift: b"".join(word(rng.choice((0, 2))) for _ in range(5)),
                  MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
    right = rng.random() < 0.5
    first = 1 + rng.choice((0, 1, 2))
    released = first + 1 + rng.choice((0, 1))
    click = released + 1 + rng.choice((0, 1, 2))
    stores = [_store(shift, SELECT_POLL_PC, first, MOUSE_BUTTONS, 2 if right else 1),
              _store(shift, SELECT_POLL_PC, released, MOUSE_BUTTONS, 0),
              _store(shift, SELECT_POLL_PC, click, MOUSE_BUTTONS, 2)]
    last = click
    if x == STAY_X:                                   # moved there; a release re-arms; the second click ends it
        release = click + 1 + rng.choice((0, 1))
        last = release + 1 + rng.choice((0, 1))
        stores += [_store(shift, SELECT_POLL_PC, release, MOUSE_BUTTONS, 0), _store(shift, SELECT_POLL_PC, last, MOUSE_BUTTONS, 2)]
    elif x == BESIDE_X:                               # nothing, until the mouse is over "take off"
        last = click + 1 + rng.choice((0, 1))
        stores.append(_store(shift, SELECT_POLL_PC, last, MOUSE_X + 1, TAKE_OFF_X))
    swaps = 1 + (SHUTTER_FRAMES if right else 0) + (last - released) + 1   # closed, opening, a pass a poll, the board
    _flip(rng, shift, pokes, swaps=swaps, schedule=stores)
    pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {SELECT_POLL_PC + shift})
    return pokes, player


def _many(rng, shift):
    """batch 74's choose_owned_astronef case, the player owning two or more astronefs"""
    _, pokes = next(_choose(rng, shift))
    _owned(pokes, shift, pokes[G["current_player"] + shift][1], rng.choice((2, 3)))
    return pokes


@case("astronef_dialog", count=24, poison=False, max_insns=400_000_000)
def astronef_dialog(rng, shift):
    while True:
        yield [], (_many(rng, shift) if rng.random() < 0.2 else _question(rng, shift)[0])


@case("ask_take_off", count=16, poison=False, max_insns=400_000_000)
def ask_take_off(rng, shift):
    """the current player asked: a human (the question), or a computer (0 at once, nothing scheduled)"""
    while True:
        pokes, player = _question(rng, shift)
        kinds = bytearray(pokes[G["player_is_computer"] + shift])
        computer = rng.random() < 0.4
        kinds[2 * player:2 * player + 2] = word(rng.choice((1, 3)) if computer else 0)
        pokes[G["player_is_computer"] + shift] = bytes(kinds)
        if computer:
            pokes = {k: v for k, v in pokes.items() if k not in (SCHEDULE, WAIT_SITES)}
        yield [player], pokes
