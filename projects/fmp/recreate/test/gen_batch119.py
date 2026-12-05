"""Case generators for batch 119: human_turn, a human player's turn: the stuck flags, the action points, the board loop,
the points banked.

Batch 118's cases (turn_script: the move scene, its skirmish, one to three stories, the timer's event), with the turn's
points made the way human_turn makes them: a base pushed by play_turn, what the player banked last turn (0, 5 or 10) and
five per astronef owned past the first, set before the stories aim (the scene's ACTION_POINTS holds the same sum), so
they aim as they will run. What is left at the end is banked: below five, a multiple of five, or past ten (cut to ten). d4 / d5 are play_turn's,
which human_turn hands the loop untouched (catalog regs=(None, "d4", "d5")). Host only.
"""
from itertools import count

from recreate_kit.batch.cases import case
from gen_batch118 import G, _settle, play_turn_regs, turn_script, word

ASTRONEF_POINTS = 5            # human_turn's muls.w #5 per astronef owned past the first
BANKED = (0, 5, 10)            # what bank_turn_points can leave a player


def _set_player_word(pokes, table, player, value):
    """this player's word of a per-player table, inside the scene's poke of the whole table when it made one"""
    if table in pokes:
        words = bytearray(pokes[table])
        words[2 * player:2 * player + 2] = word(value)
        pokes[table] = bytes(words)
    else:
        pokes[table + 2 * player] = word(value)


@case("human_turn", count=60, poison=False, max_insns=2_000_000_000)
def human_turn(rng, shift):
    for n in count():
        if shift:
            return
        base, banked, owned = rng.randrange(0, 16), rng.choice(BANKED), rng.choice((1, 1, 2, 3))

        def points(rng, pokes, player):
            """the player's tables as human_turn reads them, before the stories aim: their sum is the turn's points"""
            for table, value in (("player_astronefs_owned", owned), ("saved_action_points", banked)):
                _set_player_word(pokes, G[table] + shift, player, value)
            return base + banked + (owned - 1) * ASTRONEF_POINTS

        made = turn_script(rng, shift, points)
        if made is None:
            continue
        pokes, script = made
        args = [base] + play_turn_regs(rng)
        if _settle(rng, pokes, shift, args, script, name="human_turn") is None:
            continue
        yield args, pokes
