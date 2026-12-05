"""Case generators for batch 97: computer_turn, a computer player's whole turn -- its action points, the alliances
with humans that break, the kind's value tables, then the last turn's gathering and take-off, or the fight (captures
and shots while any can be planned), the points kept back, and the gathering at the astronefs (turns 23-24) or the
ore errands (before), the rest banked.

Batch 96's scene: batch 92's board with the tide's flags and the path maps, the current player's astronef on it and a
few crabs and barges its carriers, the move graphs built as batch 94's are. The cases cycle through the turn's
branches (SCENARIOS): the last turn, the gathering turns, the ore turns, each with a kind (AI_KIND_SINKER often) and
humans around to break alliances with. Every move and the take-off are animated with their sounds: batch 92's
_settle cannot place their clears here: a capture whose take-over finds a sound still playing is refused, and the
fight loop plans the same capture for ever, so the C run that finds the waits never ends. Each sound wait the turn
reaches (the take-off's too) gets one repeating clear instead (the kit's OS_SCHED_EVERY_STORE, new here): every wait
ends at its first poll, as when a short sample plays out. Host only, as its callees.
"""

import harness
import catalog
from recreate_kit import project
from recreate_kit.batch import cases
import emu  # noqa: E402  (on the path once harness is imported)
from recreate_kit.batch.cases import HW_SEED, SCHEDULE, WAIT_SITES, case
from gen_batch12 import _noise
from gen_batch31 import BUFFER as OVERVIEW_BUFFER, PAK_SCREEN_BUFFER
from gen_batch34 import AI_GRAPH_LIST_ENDS_2
from gen_batch62 import _set
from gen_batch60 import SAMPLE_PLAYING
from gen_batch77 import TAKE_OFF_SAMPLE_WAIT_PC
from gen_batch92 import SOUND_WAIT_PCS, _finish, _retide, _scene, _scratch
from gen_batch7 import neighbours_of
from gen_batch91 import _record
from gen_batch93 import MOUNTAIN, _flag_low, _mountain_pairs, _place, _ring
from gen_batch94 import _move_graphs
from gen_batch96 import _carriers, _no_ore
from gen_misc import MINIMAP, input_release_sites
from world import ASTRONEF, BOARD_ROWS, COL, G, HEXES, ORE_FIRST, OWNER, ROW, TANK, TURRET, TYPE, UNIT_MAP, long, word

OVERVIEW_BANKS, ORE_SPRITES = (0x2b110, 0x2b1bc, 0x2b122), 0x2b108   # draw_overview's banks, as batch 38's
# the second move graphs' list ends (the game sets these pointers outside the turn; computer_turn carves only their
# neighbour slots, from the full-screen buffer): a word per hex for each class, clear of the scene's other buffers
LIST_ENDS_2, LIST_ENDS_2_STRIDE, CLASSES = 0xb2000, 0x800, 3
TURN_WAITS = SOUND_WAIT_PCS + (TAKE_OFF_SAMPLE_WAIT_PC,)
LAST_TURN = 25
AI_KIND_SINKER = 5
KINDS = 6                                         # PLAYER_KIND: 1-6 a computer kind
# (phase, points, touch): the last turn takes off, turns 23-24 gather at the astronefs, before them the ore errands; with
# few action points (0-5), some (5-10), many (15-25: more than 10 left after the fight keeps 10 back) or a rich idle
# turn's 30 (nothing to spend them on: more than 10 banked, cut to 10). The touches: pairs of the player's tanks on
# adjacent mountains (the split before the fight), with another player's tank on a mountain beside them (a capture or
# shot from a mountain pays its points one by one, and those counted points split more tanks after the fight), ore
# around its astronef (loaded
# while points last), nothing to do (no ore, its carriers another player's). The last turn has no points ("none"): its
# gathering (ai_return_to_astronefs mode 0) chooses a unit an astronef refuses again and again for a 0-step move that
# spends nothing, and the original loops for ever (batch 94's cases; the game's own loads never fail there).
SCENARIOS = (("ore", "some", ""), ("last", "none", ""), ("ore", "few", "mountains"), ("gather", "some", ""),
             ("ore", "many", "ore ring"), ("last", "none", "mountains"), ("gather", "few", ""), ("ore", "rich", "idle"),
             ("gather", "many", "mountain fight"), ("ore", "few", "ore ring"), ("last", "none", ""),
             ("ore", "some", "mountain fight"), ("gather", "rich", "idle"), ("ore", "some", "ore ring"), ("ore", "many", ""),
             ("gather", "some", "mountain fight"))
# per tier: (base points, banked points, astronefs owned) to draw from
POINTS = {"none": ((0,), (0,), (1,)), "few": ((0, 5), (0,), (1,)), "some": ((5,), (0, 5), (1,)), "many": ((10,), (5, 10), (1, 2)), "rich": ((15,), (10,), (2,))}
ORE_RING_DENSITY = 0.4


def _words(values):
    return b"".join(word(v) for v in values)


def _overview(rng, pokes, shift):
    """computer_view_update's scene (batch 38's): draw_overview's banks and the full-screen buffer, which computer_turn
    also carves the second move graphs' neighbour slots from, and those graphs' list ends; the tide stays the scene's"""
    for pointer in OVERVIEW_BANKS:
        pokes[pointer + shift] = pokes[ORE_SPRITES + shift]
    pokes.update({PAK_SCREEN_BUFFER + shift: long(OVERVIEW_BUFFER), OVERVIEW_BUFFER: _noise(rng, 32000),
                  MINIMAP + shift: word(rng.randrange(3)),
                  AI_GRAPH_LIST_ENDS_2 + shift: b"".join(long(LIST_ENDS_2 + k * LIST_ENDS_2_STRIDE) for k in range(CLASSES))})


def _settle_every(rng, shift, pokes, args, name="computer_turn", extra_sites=()):
    """the swaps' tick, and a repeating SAMPLE_PLAYING clear (a store, not batch 38's add) at each sound wait: the case's
    C, run on a scratch image, says which of the swap and sound sites the turn reaches (a schedule entry the run never
    uses is refused). `name`, `extra_sites`: a caller running the turn inside another routine, and that routine's sites"""
    _finish(rng, shift, pokes)
    base, swap_sites = pokes[SCHEDULE], set(pokes[WAIT_SITES])
    # input_release_sites: wait_click_or_4s's (a capture)
    sites = sorted(swap_sites | set(TURN_WAITS) | input_release_sites(shift) | set(extra_sites))
    clears = {pc: {"pc": pc, "nth": 1, "addr": SAMPLE_PLAYING, "width": 2, "value": 0, "every": True, "store": True}
              for pc in TURN_WAITS}
    function = catalog.BY_NAME[name]
    scratch = _scratch(pokes, shift)
    # armed as the differential arms it: the hardware seeds too, which _scratch leaves out (the sounds' MFP reads)
    harness.arm_candidate(hw_seed=pokes.get(HW_SEED), scheduled=emu.schedule_entries(base + list(clears.values())), sites=sites)
    cases.bind(harness._lib, function)(scratch, *cases.c_arguments(function, args))
    assert not harness._lib.g_os_refusal_count(), f"{name}'s scratch run was refused: the case leaves the model"
    polls = {pc: harness._lib.g_sched_site_polls(i) for i, pc in enumerate(sites)}
    reached = {pc for pc, n in polls.items() if n}
    pokes[SCHEDULE] = (base if reached & swap_sites else []) + [clears[pc] for pc in TURN_WAITS if pc in reached]
    pokes[WAIT_SITES] = sorted(reached)
    return sum(polls[pc] for pc in swap_sites)


def _mountain_target(rng, pokes, shift, player, placed):
    """another player's tank (one of the world's units, not a turret or astronef) on a free mountain hex beside the
    first of the placed mountain tanks"""
    at = _record(pokes, placed[0], COL) * BOARD_ROWS + _record(pokes, placed[0], ROW)
    free = [nb for nb in neighbours_of(*divmod(at, BOARD_ROWS)) if _flag_low(pokes, nb) & MOUNTAIN and not pokes[UNIT_MAP][nb]]
    if not free:
        return
    target = rng.choice([u for u in range(1, 0x51) if u not in placed and _record(pokes, u, TYPE) not in (TURRET, ASTRONEF)])
    _set(pokes, target, TYPE, [TANK])
    _set(pokes, target, OWNER, [player % 4 + 1])
    _place(pokes, shift, target, rng.choice(free))


def _touch(rng, pokes, shift, touch, player, astronef, carriers):
    """the scenario's touch on the scene (before the move graphs are built from it)"""
    if touch in ("mountains", "mountain fight"):
        placed = _mountain_pairs(rng, pokes, shift, rng.choice((1, 2)))
        if touch == "mountain fight" and placed:    # another player's tank on a mountain beside the pair: a capture or
            _mountain_target(rng, pokes, shift, player, placed)   # shot from a mountain carries points (PLAN_BONUS)
    elif touch == "ore ring":
        units = bytearray(pokes[UNIT_MAP])
        for hx in _ring(pokes, shift, astronef):
            if 0 <= hx < HEXES and not units[hx] and rng.random() < ORE_RING_DENSITY:
                units[hx] = rng.choice((ORE_FIRST, rng.randrange(ORE_FIRST, 0x100)))
        pokes[UNIT_MAP] = bytes(units)
        _retide(pokes, shift)
    elif touch == "idle":
        _no_ore(pokes)
        for carrier in carriers:
            _set(pokes, carrier, OWNER, [player % 4 + 1])
        _retide(pokes, shift)


def _random(rng, pokes, kind):
    """XBIOS Random's one value for the run (the model returns it at every call): & 7 == 0 breaks every alliance with
    an active human, & 3 == 0 lets kind AI_KIND_SINKER sink a unit of player (& 3) + 1 = 1"""
    value = rng.randrange(1 << 24)
    pick = rng.random()
    if pick < 0.3:
        value &= ~7
    elif pick < 0.45 or (kind == AI_KIND_SINKER and pick < 0.7):
        value = (value & ~3) | 4
    pokes[harness.OS_RANDOM_VALUE] = long(value)
    return value


def _players(rng, pokes, shift, player, kind, random):
    """the current player a computer of `kind`; the others active or not, human or computer, allied with it or not.
    When kind AI_KIND_SINKER sinks (Random & 3 == 0), the victim is player 1: an active human, or no human at all
    (player 1 the current player), else the original's pick loops for ever (batch 28's cases). Another player is always
    active, so an astronef capture never ends the game"""
    players = int.from_bytes(pokes[G["num_players"] + shift], "big")
    kinds = [0] + [rng.choice((0, 0, rng.randint(1, KINDS))) for _ in range(4)]
    active = [0] + [int(rng.random() < 0.8) for _ in range(4)]
    if kind == AI_KIND_SINKER and not random & 3:
        if player == 1:
            kinds = [0] + [rng.randint(1, KINDS) for _ in range(4)]
        else:
            kinds[1], active[1] = 0, 1
    kinds[player], active[player] = kind, 1
    others = [p for p in range(1, players + 1) if p != player]
    if not any(active[p] for p in others):      # another player active: a capture never leaves the player alone
        active[rng.choice(others)] = 1           # (capture_astronef's end_of_game, batch 87's)
    pokes[G["player_is_computer"] + shift] = _words(kinds)
    pokes[G["player_active"] + shift] = _words(active)
    matrix = bytearray(pokes[G["alliance_matrix"] + shift])
    for other in range(1, players + 1):
        if other != player and rng.random() < 0.6:   # allied both ways: the break clears both
            matrix[other * 16 + player * 2:other * 16 + player * 2 + 2] = word(1)
            matrix[player * 16 + other * 2:player * 16 + other * 2 + 2] = word(1)
    pokes[G["alliance_matrix"] + shift] = bytes(matrix)


def computer_scene(rng, shift, n):
    """the n-th case's scene before _settle_every: (pokes, [base, kind], the current player)"""
    phase, tier, touch = SCENARIOS[n % len(SCENARIOS)]
    bases, banks, astronefs = POINTS[tier]
    pokes = _scene(rng, shift)
    player, astronef, carriers = _carriers(rng, pokes, shift)
    _touch(rng, pokes, shift, touch, player, astronef, carriers)
    kind = AI_KIND_SINKER if rng.random() < 0.35 else rng.randint(1, KINDS)
    _players(rng, pokes, shift, player, kind, _random(rng, pokes, kind))
    turn = {"last": LAST_TURN, "gather": rng.choice((23, 24)), "ore": rng.randint(3, 22)}[phase]
    pokes[G["turn_number"] + shift] = word(turn)
    # every other player owns two astronefs: an astronef capture never puts its loser out, so the game never ends
    # inside the turn (end_of_game needs batch 86's input script; batch 87's cases run it)
    pokes[G["player_astronefs_owned"] + shift] = _words(rng.choice(astronefs) if p == player else 2 for p in range(5))
    banked = bytearray(pokes[G["saved_action_points"] + shift])
    banked[2 * player:2 * player + 2] = word(rng.choice(banks))
    pokes[G["saved_action_points"] + shift] = bytes(banked)
    base = rng.choice(bases)
    _overview(rng, pokes, shift)
    _move_graphs(pokes, shift)
    return pokes, [base, kind], player


DRAWN_CASES = 32
# then scenes the fight leaves exactly 5 or 10 points in, where BONUS_ACTION_POINTS' `> 10` / `> 5` decide (STATUS,
# "Mutation rerun, 2026-12-04"): judged by the original's run to just past ai_fight, not by the C (a mutant must not
# pick its own cases)
EXACT_POINTS, EXACT_CASES, AFTER_FIGHT_PC, ACTION_POINTS = (5, 10), 2, 0x1ef4c, 0x2ac12
EXACT_TRIES = 500                                     # scenes tried for them (each a whole oracle turn)
STACK_ARGS = emu.STACK_TOP + 4                        # where the original finds its stack arguments (suite.py's ARGS)


def _points_after_fight(pokes, shift, args):
    """ACTION_POINTS where the original's computer_turn has just run ai_fight, or None"""
    function = catalog.BY_NAME["computer_turn"]
    image, schedule = cases.split_schedule(pokes)
    image = {k: v for k, v in image.items() if isinstance(k, int)}
    image[STACK_ARGS] = cases.stack_bytes(function, args)
    try:
        memory, _, _ = emu.run(harness.make_image(image), function.entry, dict(project.current().batch.entry_regs),
                               stop_pc=AFTER_FIGHT_PC + shift, max_insns=2_000_000_000, **schedule)
    except RuntimeError:
        return None
    return int.from_bytes(bytes(memory[ACTION_POINTS + shift:ACTION_POINTS + shift + 2]), "big", signed=True)


@case("computer_turn", count=DRAWN_CASES + EXACT_CASES * len(EXACT_POINTS), poison=False, max_insns=2_000_000_000, shards=4)
def computer_turn(rng, shift):
    """the drawn scenes, then EXACT_CASES scenes leaving each of EXACT_POINTS after the fight"""
    if shift:
        return
    for n in range(DRAWN_CASES):
        pokes, args, _ = computer_scene(rng, shift, n)
        _settle_every(rng, shift, pokes, args)
        yield args, pokes
    wanted = {points: EXACT_CASES for points in EXACT_POINTS}
    for n in range(DRAWN_CASES, DRAWN_CASES + EXACT_TRIES):
        if not any(wanted.values()):
            return
        pokes, args, _ = computer_scene(rng, shift, n)
        if int.from_bytes(pokes[G["turn_number"] + shift], "big") == LAST_TURN:
            continue                                  # the last turn keeps no points back
        _settle_every(rng, shift, pokes, args)
        points = _points_after_fight(pokes, shift, args)
        if wanted.get(points):
            wanted[points] -= 1
            yield args, pokes
