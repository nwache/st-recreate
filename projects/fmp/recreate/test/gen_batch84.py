"""Case generators for batch 84: turn21_take_off_decision, the turn-21 question put to every active player, then the
take-off of those who said yes -- every human's answer a scripted session (batch 75's question), chained on the run's
poll count.

Per active player, first round: the wait for a release (one poll; the previous answer's button let go there, the
mouse moved onto this player's answer), begin_player_turn's banner (BANNER_FRAMES polls), then for a human the
question: a press (a right one opens the shutter), its release, and a click on "take off" (ends it at once) or two on
"stay" (a release between). A computer answers no without a poll. Second round, for the one player who said yes: the
release wait, the banner again, and its astronef's take-off (batch 77: the departing path, its sample wait one store).
At most one take-off a case: a second's sounds would cut the first's. Swaps go through the kit's repeating tick. Host
only.
"""
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch9 import _cursor
from gen_batch12 import _noise
from gen_batch16 import BANK
from gen_batch22 import ASTRONEF_CHOSEN
from gen_batch31 import PAK_SCREEN_BUFFER
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import FRONT, SCREEN_FRONT, _flip
from gen_batch39 import PLAYER_VIEW_STATE, SHUTTER_SPRITES, _view
from gen_batch60 import SAMPLE_PLAYING
from gen_batch62 import _set
from gen_batch73 import MOUSE_X, PAK_BUFFER
from gen_batch75 import ANSWER_Y, ASTRONEFS_OWNED, STAY_X, TAKE_OFF_X
from gen_batch77 import TAKE_OFF_SAMPLE_WAIT_PC, _take_off_scene
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import ASTRONEF, G, OWNER, TYPE, long, word

BANNER_FRAMES = 50
LANDING_STATE = 0x2abbe                           # PLAYER_ASTRONEF's sixth word: the slot the decision walks past the players
LEFT, RIGHT = 1, 2


def _store(shift, pc, nth, addr, value, width=1):
    return {"pc": pc + shift, "nth": nth, "addr": addr + shift, "width": width, "value": value}


def _question(rng, shift, stores, poll, take_off):
    """one human's answer from poll `poll` on: the press, its release, the answer's click(s); the last poll"""
    first = poll + 1 + rng.choice((0, 1, 2))
    released = first + 1 + rng.choice((0, 1))
    click = released + 1 + rng.choice((0, 1, 2))
    stores += [_store(shift, SELECT_POLL_PC, first, MOUSE_BUTTONS, rng.choice((LEFT, RIGHT))),
               _store(shift, SELECT_POLL_PC, released, MOUSE_BUTTONS, 0),
               _store(shift, SELECT_POLL_PC, click, MOUSE_BUTTONS, RIGHT)]
    if take_off:
        return click
    release = click + 1 + rng.choice((0, 1))          # "stay": moved there; a release re-arms; the second click ends it
    last = release + 1 + rng.choice((0, 1))
    stores += [_store(shift, SELECT_POLL_PC, release, MOUSE_BUTTONS, 0), _store(shift, SELECT_POLL_PC, last, MOUSE_BUTTONS, RIGHT)]
    return last


@case("turn21_take_off_decision", count=16, poison=False, max_insns=2_000_000_000)
def turn21_take_off_decision(rng, shift):
    while True:
        pokes = _take_off_scene(rng, shift)
        players = int.from_bytes(pokes[G["num_players"] + shift], "big")
        pokes.update(_cursor(rng, shift))
        active = sorted(rng.sample(range(1, players + 1), rng.randint(1, min(players, 3))))
        computers = {p for p in active if rng.random() < 0.25}
        pokes.update({SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, 32000), PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER),
                      SHUTTER_SPRITES + shift: long(BANK),
                      G["player_active"] + shift: b"".join(word(int(p in active)) for p in range(5)),
                      G["player_is_computer"] + shift: b"".join(word(rng.choice((1, 3)) if p in computers else 0) for p in range(5)),
                      ASTRONEFS_OWNED + shift: b"".join(word(rng.choice((1, 1, 0, 0xffff))) for _ in range(5)),
                      ASTRONEF_CHOSEN + shift: b"".join(word(rng.choice((0, 2)) if 1 <= p <= players else 0) for p in range(6)),
                      PLAYER_VIEW_STATE + shift: b"".join(_view(rng) for _ in range(5)), LANDING_STATE + shift: word(0),
                      MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
        for player in range(1, players + 1):          # each slot's astronef its player's own (world.py may retype unit 84)
            _set(pokes, 0x50 + player, TYPE, [ASTRONEF])
            _set(pokes, 0x50 + player, OWNER, [player])
        humans = [p for p in active if p not in computers]
        leaver = rng.choice(humans + [None]) if humans else None   # at most one says yes
        stores, poll, held = [], 0, False
        for player in active:
            poll += 1                                 # the release wait: last answer's button let go, the mouse moved
            if held:
                stores.append(_store(shift, SELECT_POLL_PC, poll, MOUSE_BUTTONS, 0))
            x = TAKE_OFF_X if player == leaver else STAY_X
            stores += [_store(shift, SELECT_POLL_PC, poll, MOUSE_X, x, 2), _store(shift, SELECT_POLL_PC, poll, MOUSE_X + 2, ANSWER_Y, 2)]
            poll += BANNER_FRAMES
            if player in humans:
                poll, held = _question(rng, shift, stores, poll, player == leaver), True
        if leaver:                                    # the second round: release, banner, take-off
            poll += 1
            stores.append(_store(shift, SELECT_POLL_PC, poll, MOUSE_BUTTONS, 0))
            stores.append(_store(shift, TAKE_OFF_SAMPLE_WAIT_PC, 1 + rng.choice((0, 1, 3)), SAMPLE_PLAYING, 0, 2))
        _flip(rng, shift, pokes, ticking=True, schedule=stores, polled=True)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {TAKE_OFF_SAMPLE_WAIT_PC + shift})
        yield [], pokes
