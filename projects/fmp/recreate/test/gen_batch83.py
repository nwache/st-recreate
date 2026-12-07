"""Case generators for batch 83: turn_landing, the landing turn -- every active player human, each landing a scripted
session (batch 82's Script), chained on the run's shared wait counters.

Per active player: turn_landing's wait for a release (one poll; a button the previous landing left down is let go
there), its wait for the sound's end (one re-read, or a store when the previous landing was cut short while a sound
still played), begin_player_turn's banner (BANNER_FRAMES polls), then the landing. Each player's view record puts
the view near (0, 0) with an even column, as batch 82 needs. One or two players are active: two landings need the
oracle's write ledger at 16M events (4M overflowed). From the second human on, the overview reads turn_landing's d4
(the last site) as its first redraw flag and adds a release wait (Script.landing's entry_d4). The computer branch is not exercised (a computer's animated
landing alone is batch 78's whole budget). Host only.
"""
from recreate_kit.batch.cases import WAIT_SITES, case
from gen_batch33 import VIEW_ROW
from gen_batch39 import PLAYER_VIEW_STATE, _view
from gen_batch60 import SAMPLE_PLAYING
from gen_batch82 import SITES, Script, landing_scene, near_view
from gen_misc import MOUSE_BUTTONS, input_release_sites
from world import G, word

BANNER_FRAMES = 50
VIEW_RECORD, VIEW_COL_WORD, VIEW_ROW_WORD = 24, 9, 10   # load_player_view's record: the view's column, then its row
SAMPLE_WAIT_PC = 0x1033e


def _record(rng, view):
    words = bytearray(_view(rng))
    words[2 * VIEW_COL_WORD:2 * VIEW_COL_WORD + 2] = word(view[0])
    words[2 * VIEW_ROW_WORD:2 * VIEW_ROW_WORD + 2] = word(view[1])
    return bytes(words)


@case("turn_landing", count=16, poison=False, max_insns=3_000_000_000)
def turn_landing(rng, shift):
    # Script finds the clicked hexes with the original on a scratch image at the Ghidra addresses (gen_batch82._hex_under):
    # drawn at shift 0 only (test_splice runs them there)
    while not shift:
        pokes = landing_scene(rng, shift)
        players = int.from_bytes(pokes[G["num_players"] + shift], "big")
        active = rng.sample(range(1, players + 1), rng.choice((1, 2, 2)))
        views = [near_view(rng) for _ in range(5)]
        zones = rng.sample(SITES, 2 * len(active))
        stale = [rng.choice([s for s in SITES if s not in zones]) for _ in range(players + 1)]
        pokes.update({G["player_active"] + shift: b"".join(word(int(p in active)) for p in range(5)),
                      G["player_is_computer"] + shift: word(0) * 5,
                      PLAYER_VIEW_STATE + shift: b"".join(_record(rng, view) for view in views),
                      VIEW_ROW + shift: word(views[0][1]) + word(views[0][0])})
        script, used, playing, button, fits = Script(rng, shift), [], False, 0, True
        sample_reads = 0
        for player in sorted(active):
            script.poll += 1                          # the release wait: a button still down is let go at its poll
            if button:
                script.select(script.poll, MOUSE_BUTTONS, 0)
            sample_reads += 1                         # the sound's end: a store when one still plays
            if playing:
                script.stores.append({"pc": SAMPLE_WAIT_PC + shift, "nth": sample_reads, "addr": SAMPLE_PLAYING + shift,
                                      "width": 2, "value": 0})
            script.poll += BANNER_FRAMES
            n = sorted(active).index(player)
            markable = [p for p in range(1, players + 1) if p not in active or p >= player]
            end = script.landing(pokes, player, views[player], zones[2 * n], zones[2 * n + 1], stale, used, markable,
                                 entry_d4=zones[2 * (n - 1)] if n else 0)   # the last site, in turn_landing's d4
            if end is None:
                fits = False
                break
            playing, button = end                     # (each lands in its own zone: no later player's is an earlier one's)
        if not fits:
            continue
        pokes[G["player_landing_site"] + shift] = b"".join(word(s) for s in stale + [0] * (5 - len(stale)))
        script.finish(pokes, SAMPLE_WAIT_PC)
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | input_release_sites(shift))   # wait_click_or_4s's
        yield [], pokes
