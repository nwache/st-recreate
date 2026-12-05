"""Case generators for batch 73: propose_alliance over batch 61's board scene.

Its waits are scheduled writes (batch 37's model): a press at poll_select_input's site (left, or right, which opens
the shutter in 33 frames), the release, then the choice -- an F1-F4 key stored at a poll, or a right click on a
player's slot (or beside them). xbios_random answers OS_RANDOM_VALUE to both its calls: the alliance's side one time
in 32, the acceptance on its low bit. An accepted offer waits for the input's release (wait_input_released's two
reads, scheduled too) and then up to 200 VBLs. Each swap gets its VBL store (batch 38). Host only.
"""
import harness
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch9 import _cursor
from gen_batch12 import _noise
from gen_batch16 import BANK
from gen_batch31 import PAK_SCREEN_BUFFER
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import FRONT, SCREEN_FRONT, _flip
from gen_batch39 import SHUTTER_SPRITES
from gen_batch61 import _board
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import G, long, word

PAK_BUFFER = 0xa8000
MOUSE_X = 0x2a1ac                                  # then MOUSE_Y
INPUT_BUTTONS_WAIT_PC, INPUT_KEY_WAIT_PC = 0x1954a, 0x19550
SLOT_X0, SLOT_PIXELS, SLOT_Y = 128, 16, 100       # the player slots' rects (PLAYER_SLOT_RECTS, $29C28)
F1 = 0x3b
SHUTTER_FRAMES = 33


def _store(shift, pc, nth, addr, value):
    return {"pc": pc + shift, "nth": nth, "addr": addr + shift, "width": 1, "value": value}


@case("propose_alliance", count=24, poison=False, max_insns=400_000_000)
def propose_alliance(rng, shift):
    while True:
        pokes = _board(rng, shift)
        pokes.update(_cursor(rng, shift))
        random = rng.choice((0, 1, 2, 3, 0x21, rng.randrange(1 << 32)))
        x = rng.choice((SLOT_X0 + rng.randrange(4) * SLOT_PIXELS + 5, SLOT_X0 + rng.randrange(4) * SLOT_PIXELS + 5, 20))
        pokes.update({SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000), PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER),
                      SHUTTER_SPRITES + shift: long(BANK), harness.OS_RANDOM_VALUE: long(random),
                      MOUSE_X + shift: word(x) + word(SLOT_Y), MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
        right = rng.random() < 0.5
        first = 1 + rng.choice((0, 1, 3))
        released = first + 1 + rng.choice((0, 1))
        choose = released + 1 + rng.choice((0, 2))
        by_key = rng.random() < 0.5
        stores = [_store(shift, SELECT_POLL_PC, first, MOUSE_BUTTONS, 2 if right else 1),
                  _store(shift, SELECT_POLL_PC, released, MOUSE_BUTTONS, 0)]
        if by_key and rng.random() < 0.25:            # F5 first: no choice, the loop polls on to a right click
            stores += [_store(shift, SELECT_POLL_PC, choose, LAST_KEY, F1 + 4), _store(shift, SELECT_POLL_PC, choose + 1, LAST_KEY, 0),
                       _store(shift, SELECT_POLL_PC, choose + 2, MOUSE_BUTTONS, 2)]
            by_key = False
            player = (x - SLOT_X0) // SLOT_PIXELS + 1 if x >= SLOT_X0 else 0
        elif by_key:
            player = rng.randrange(1, 5)
            stores.append(_store(shift, SELECT_POLL_PC, choose, LAST_KEY, F1 + player - 1))
        else:
            player = (x - SLOT_X0) // SLOT_PIXELS + 1 if x >= SLOT_X0 else 0
            stores.append(_store(shift, SELECT_POLL_PC, choose, MOUSE_BUTTONS, 2))
        for table in ("player_active", "player_is_computer"):   # slot 0 set now and then: a click beside the slots is no one
            if rng.random() < 0.5:
                pokes[G[table] + shift] = word(1) + pokes[G[table] + shift][2:]
        active = pokes[G["player_active"] + shift][2 * player:2 * player + 2] if player else b"\0\0"
        computer = pokes[G["player_is_computer"] + shift][2 * player:2 * player + 2] if player else b"\0\0"
        if player and any(active) and any(computer) and random & 1:   # accepted: the input released, key then button
            if by_key:
                stores.append(_store(shift, INPUT_KEY_WAIT_PC, 1 + rng.choice((0, 1)), LAST_KEY, 0))
            else:
                stores.append(_store(shift, INPUT_BUTTONS_WAIT_PC, 1 + rng.choice((0, 2)), MOUSE_BUTTONS, 0))
        _flip(rng, shift, pokes, swaps=1 + (SHUTTER_FRAMES if right else 0) + 1 + 1, schedule=stores)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {SELECT_POLL_PC + shift, INPUT_BUTTONS_WAIT_PC + shift,
                                                              INPUT_KEY_WAIT_PC + shift})
        yield [], pokes
