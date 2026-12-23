"""Case generators for batch 81: turn_deployment, the deployment turn -- the author's plan for the human screens: every
player human, each one's human_deploy a scripted session.

Polls of poll_select_input are counted across the whole run, so each player's script is placed by arithmetic: its
wait for a release (one poll), begin_player_turn's banner (BANNER_FRAMES polls, nothing pressed), human_deploy's
opening wait (one), then its passes -- a few idle ones, then the turn timer's event (TIMER_EVENT) ends that player's
deployment. Every player is human: a computer's units placed from its file (types and facings the file sets) draw
sprites past the scene's test bank, which the host C reads out of bounds. Swaps go through the kit's repeating tick. Batch 80's scene rules hold: no astronef in a hold list
(its panel sprite runs past the test bank). Host only.
"""
from pathlib import Path

import harness
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch23 import _scene
from gen_batch33 import VIEW_ROW
from gen_batch37 import SELECT_POLL_PC
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch40 import MAX_COL, MAX_ROW
from gen_batch60 import _state as _sound
from gen_batch62 import _set
from gen_misc import LAST_KEY, MOUSE_BUTTONS, input_release_sites
from world import ASTRONEF, G, RECORD, TANK, TYPE, UNIT_LISTS, UNIT_TABLE, word

BIN = Path(__file__).resolve().parents[2] / "bin"
TIMER_EVENT = 0x2ae34
BANNER_FRAMES = 50
UNIT_LIST_STRIDE = 0x50
DEPLOY_SITES = sorted(int(path.stem[-2:]) for path in BIN.glob("DEPLOI*.DEP"))


@case("turn_deployment", count=10, poison=False, max_insns=2_000_000_000)
def turn_deployment(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        _board(rng, shift, pokes)
        pokes.update(_sound(rng, shift))
        players = int.from_bytes(pokes[G["num_players"] + shift], "big")
        active = [rng.random() < 0.9 for _ in range(players)]
        computer = 0                                  # all human (a computer's file-placed units overrun the test sprite bank)
        sites = [rng.choice(DEPLOY_SITES) for _ in range(5)]
        pokes.update({VIEW_ROW + shift: word(rng.randrange(0, MAX_ROW + 1)) + word(rng.randrange(0, MAX_COL + 1)),
                      G["player_active"] + shift: word(0) + b"".join(word(int(a)) for a in active) + bytes(2 * (4 - players)),
                      G["player_is_computer"] + shift: b"".join(word(1 if p == computer else 0) for p in range(5)),
                      G["player_landing_site"] + shift: b"".join(word(site) for site in sites),
                      MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0", TIMER_EVENT + shift: word(0)})
        for player in range(1, 5):                    # no astronef in a hold list (batch 80)
            for member in pokes.get(UNIT_LISTS + player * UNIT_LIST_STRIDE, b""):
                if member and pokes[UNIT_TABLE][member * RECORD + TYPE] == ASTRONEF:
                    _set(pokes, member, TYPE, [TANK])
        if computer and active[computer - 1]:
            staged, _ = harness.stage_files([(f"deploi{sites[computer]:02d}.dep", (BIN / f"DEPLOI{sites[computer]:02d}.DEP").read_bytes())])
            pokes.update(staged)
        stores, poll = [], 0
        for player in range(1, players + 1):
            if not active[player - 1]:
                continue
            poll += 1 + BANNER_FRAMES                 # the release wait, the banner
            if player == computer:
                continue                              # computer_deploy and wait_click_or_4s poll nothing
            poll += 1 + 1 + rng.choice((0, 1, 2))     # human_deploy's opening wait, its idle passes
            stores.append({"pc": SELECT_POLL_PC + shift, "nth": poll, "addr": TIMER_EVENT + shift, "width": 2, "value": 1})
        _flip(rng, shift, pokes, ticking=True, schedule=stores, polled=True)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | input_release_sites(shift))   # wait_click_or_4s's
        yield [], pokes
