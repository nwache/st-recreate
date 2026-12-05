"""Case generators for batch 87: capture_astronef -- the loser's astronef (a slot's own, unit 0x50 + slot) taken by
another active player, on batch 39's board with batch 60's sound state.

The loser owns one astronef (out of the game after it) or more, and other players are active or not, so the capture
either leaves two or more players -- the fanfare, "CAPTURE !", a click or 4 s -- or one, and then end_of_game runs
to its hang (catalog `stop`), its inputs batch 86's script. The astronef's cargo holds no ore: it is loaded into the
loser's astronef (itself), and each ore aboard would play a sound the fanfare must cut. Host only.
"""
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch23 import _scene
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch60 import _state as _sound
from gen_batch62 import _set
from gen_batch75 import ASTRONEFS_OWNED
from gen_batch86 import end_script
from gen_misc import LAST_KEY, MOUSE_BUTTONS, input_release_sites
from world import ASTRONEF, CARGO, G, ORE_FIRST, OWNER, RECORD, TYPE, UNIT_TABLE, word

SLOT = 1


def capture_scene(rng, shift):
    """([astronef record, new owner, loser], pokes) for one capture (batch 91's AI_ACT_CAPTURE_ASTRONEF reuses it)"""
    _, pokes = _scene(rng, shift)
    _board(rng, shift, pokes)
    pokes.update(_sound(rng, shift))
    players = int.from_bytes(pokes[G["num_players"] + shift], "big")
    loser, new_owner = rng.sample(range(1, players + 1), 2)
    others = [p for p in range(1, players + 1) if p not in (loser, new_owner)]
    active = {loser, new_owner} | {p for p in others if rng.random() < 0.5}
    owned = [rng.choice((1, 1, 2)) for _ in range(5)]
    astronef = 0x50 + loser
    _set(pokes, astronef, TYPE, [ASTRONEF])
    _set(pokes, astronef, OWNER, [loser])
    _set(pokes, astronef, SLOT, [loser])
    cargo = list(pokes[UNIT_TABLE][astronef * RECORD + CARGO:astronef * RECORD + CARGO + 4])
    _set(pokes, astronef, CARGO, [0 if item >= ORE_FIRST else item for item in cargo])
    pokes.update({G["player_active"] + shift: b"".join(word(int(p in active)) for p in range(5)),
                  ASTRONEFS_OWNED + shift: b"".join(word(n) for n in owned),
                  G["player_is_computer"] + shift: b"".join(word(rng.choice((0, 1))) for _ in range(5)),
                  MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"})
    left = len(active) - (1 if owned[loser] == 1 else 0)
    stores, sites = end_script(rng, shift, pokes) if left == 1 else ([], set())
    _flip(rng, shift, pokes, ticking=True, schedule=stores)
    pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | sites | input_release_sites(shift))   # wait_click_or_4s's
    return [UNIT_TABLE + astronef * RECORD, new_owner, loser], pokes


@case("capture_astronef", count=24, poison=False, max_insns=800_000_000)
def capture_astronef(rng, shift):
    while True:
        yield capture_scene(rng, shift)
