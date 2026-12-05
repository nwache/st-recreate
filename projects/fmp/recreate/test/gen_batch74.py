"""Case generators for batch 74: choose_owned_astronef, the player's astronefs chosen under the shutter, on batch 73's
opening (a press, left or right, then its release).

The choice loop ends on a right click beside the slots, so each case right-clicks a slot (its astronef marked when
the player owns it, the open frame redrawn) and then moves the mouse off the slots (a store to MOUSE_X's low byte at
the next poll), or right-clicks beside them at once. F1-F4 are not used: the original's key path never polls, so a
held key loops with nothing to end it. Host only.
"""
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch9 import _cursor
from gen_batch12 import _noise
from gen_batch16 import BANK
from gen_batch22 import ASTRONEF_CHOSEN, PANEL_FRAME_SPRITES
from gen_batch31 import PAK_SCREEN_BUFFER
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import FRONT, SCREEN_FRONT, _flip
from gen_batch39 import SHUTTER_SPRITES
from gen_batch61 import _board
from gen_batch73 import MOUSE_X, PAK_BUFFER, SHUTTER_FRAMES, SLOT_PIXELS, SLOT_X0, SLOT_Y, _store
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import G, OWNER, RECORD, UNIT_TABLE, long, word

BESIDE_X = 20


@case("choose_owned_astronef", count=24, poison=False, max_insns=400_000_000)
def choose_owned_astronef(rng, shift):
    while True:
        pokes = _board(rng, shift)
        pokes.update(_cursor(rng, shift))
        slot = rng.randrange(4) if rng.random() < 0.8 else None
        x = SLOT_X0 + slot * SLOT_PIXELS + 5 if slot is not None else BESIDE_X
        pokes.update({SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000), PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER),
                      SHUTTER_SPRITES + shift: long(BANK), PANEL_FRAME_SPRITES + shift: long(BANK),
                      ASTRONEF_CHOSEN + shift: b"".join(word(rng.choice((0, 1, 2))) for _ in range(5)),
                      MOUSE_X + shift: word(x) + word(SLOT_Y), MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
        player = pokes[G["current_player"] + shift][1]
        owned = False
        if slot is not None:
            astronefs = pokes[G["player_astronef"] + shift]
            astronef = int.from_bytes(astronefs[2 * (slot + 1):2 * (slot + 2)], "big")
            if rng.random() < 0.6:                    # the player's own astronef in that slot
                table = bytearray(pokes[UNIT_TABLE])
                table[astronef * RECORD + OWNER] = player
                pokes[UNIT_TABLE] = bytes(table)
            owned = pokes[UNIT_TABLE][astronef * RECORD + OWNER] == player
        right = rng.random() < 0.5
        first = 1 + rng.choice((0, 1, 3))
        released = first + 1 + rng.choice((0, 1))
        click = released + 1 + rng.choice((0, 2))
        stores = [_store(shift, SELECT_POLL_PC, first, MOUSE_BUTTONS, 2 if right else 1),
                  _store(shift, SELECT_POLL_PC, released, MOUSE_BUTTONS, 0),
                  _store(shift, SELECT_POLL_PC, click, MOUSE_BUTTONS, 2)]
        if slot is not None:                          # off the slots at the next poll: the loop ends there
            stores.append(_store(shift, SELECT_POLL_PC, click + 1, MOUSE_X + 1, BESIDE_X))
        swaps = 1 + (SHUTTER_FRAMES if right else 0) + 1 + (1 if owned else 0) + 1
        _flip(rng, shift, pokes, swaps=swaps, schedule=stores)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {SELECT_POLL_PC + shift})
        yield [], pokes
