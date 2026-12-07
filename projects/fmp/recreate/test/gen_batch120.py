"""Case generators for batch 120: play_turn, a round: the state packed, the round's banner and the tide, the penalty and
turret passes over every player, then each active player's turn.

Batch 118's human turn (turn_script) as the round's one active player: the others are inactive before the skirmish is
gathered (a rival astronef is only offered while another stays active, so with one player none is: capture_astronef
would end the game). begin_player_turn restores the player's view from its record (load_player_view), so the record is
the scene's view. Before the loop, poll_select_input's site counts wait_select_released's poll and show_player_banner's
BANNER_FRAMES (nothing pressed), so the loop's script starts past them. Now and then a mountain-tank breach of the
player's (two of its tanks on adjacent mountains, out of the view): the PENALTY message and five points off; now and then
the scheduled tide differs from the current one (apply_tide's banner) or is the same (draw_tide_banner's pair). Host
only.
"""
from itertools import count

import harness

from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch118 import (ASTRONEF_FIRST, BOARD_ROWS, G, MAP, OWNER, TYPE, UNIT_MAP, _record, _retide, _scratch, _set, _settle, _view, _word,
                          turn_script, word)
from gen_batch119 import BANKED, _set_player_word
from gen_batch93 import MOUNTAIN_TILES
from gen_batch7 import neighbours_of
from gen_batch14 import GAME_FILE_BYTES, SAVE_AREA, SAVE_BUFFER, _noise
from gen_batch16 import BANK, _bank
from gen_batch112 import DIR_SPRITES, SAVE_GAMES, selector_script
from gen_batch113 import DIALOG_Y, ENDINGS, SAVE_COL8
from gen_batch115 import GAME_DISK_FILE, MOVED_BANKS
from gen_batch38 import SELECT_POLL_PC
from gen_batch33 import TERRAIN_TILES, _tile_bank
from gen_batch40 import LOOK_TILES
from gen_batch97 import AI_KIND_SINKER, KINDS, _settle_every, computer_scene
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import ASTRONEF, COL, FLAGS, FREE, TANK, long

PANEL_Y, PANEL_X = 0x2ad46, 0x2ad48
VIEW_STATE = (0x2ae38, 0x2ae3a, 0x2ae3c, 0x2ae3e, 0x2abd2)          # VIEW_STATE_A..E
PANEL_BUTTONS_ENABLED, VIEW_STATE_F, VIEW_COL, VIEW_ROW = 0x2abf8, 0x2ae40, 0x2ab6e, 0x2ab6c
VIEW_RESTORED = (PANEL_X, PANEL_Y, *VIEW_STATE, PANEL_BUTTONS_ENABLED, VIEW_STATE_F, VIEW_COL, VIEW_ROW)   # load_player_view's
PLAYER_VIEW_STATE, PLAYER_VIEW_RECORD = 0x2ad8c, 24
TIDE_SCHEDULE, SKIP_REQUESTED = 0x2abda, 0x2abf6
PLAYER_ASTRONEF = 0x2abb4              # word per player: its astronef's unit number
BANNER_FRAMES = 50                     # show_player_banner's polls when nothing is pressed
LOOP_FIRST_POLL = 1 + 1 + BANNER_FRAMES   # nth counts from 1: wait_select_released's poll, the banner's, then the loop's
PENALTY_POINTS = 5
TIDE_SCHEDULE_TURNS = 26               # a byte per turn, 0-25
BREACH_SHARE = 0.3                     # a round with the player's mountain-tank breach
SAVE_SHARE = 0.2                       # a human's round with a save asked for
COMPUTER_EVERY = 6                     # every sixth case a computer's round (batch 97's turn), the others a human's
COMPUTER_BASE_MAX = 10                 # a computer round's base points at most: each active computer fights on them, and on 15
                                       # one round ran the original past 4.29e9 instructions (the oracle's cap is a 32-bit count)


def _keep_view(pokes, shift, player):
    """the player's view record as the scene's view, which load_player_view puts back"""
    scratch = _scratch(pokes, shift)
    record = b"".join(bytes(scratch[at:at + 2]) for at in VIEW_RESTORED)
    _set_player_record(pokes, shift, player, record)


def _set_player_record(pokes, shift, player, record):
    table = PLAYER_VIEW_STATE + shift
    at = player * PLAYER_VIEW_RECORD
    if table in pokes:
        records = bytearray(pokes[table])
        records[at:at + len(record)] = record
        pokes[table] = bytes(records)
    else:
        pokes[table + at] = record


def _breach(rng, pokes, shift, player):
    """two of the player's tanks on adjacent mountain hexes away from the view: check_mountain_tanks finds them"""
    units, terrain = bytearray(pokes[UNIT_MAP]), bytearray(pokes[MAP])
    view_col, _ = _view(pokes, shift)
    tanks = [u for u in range(1, ASTRONEF_FIRST) if _record(pokes, u, TYPE) == TANK and _record(pokes, u, OWNER) == player]
    for _ in range(50):
        col = rng.choice([c for c in range(2, 35) if not view_col - 2 <= c <= view_col + 10])
        hx = col * BOARD_ROWS + rng.randrange(2, BOARD_ROWS - 2)
        pair = [n for n in neighbours_of(*divmod(hx, BOARD_ROWS)) if not units[n]]
        if not units[hx] and pair and len(tanks) >= 2:
            break
    else:
        return False
    for unit, at in zip(rng.sample(tanks, 2), (hx, rng.choice(pair))):
        for old in range(len(units)):
            if units[old] == unit:
                units[old] = 0
        units[at] = unit
        terrain[at] = rng.choice(MOUNTAIN_TILES)
        _set(pokes, unit, COL, list(divmod(at, BOARD_ROWS)))
        _set(pokes, unit, FLAGS, [FREE])
    pokes[UNIT_MAP], pokes[MAP] = bytes(units), bytes(terrain)
    _retide(pokes, shift)
    return True


def _round(pokes, shift, players):
    """what play_turn reads before the turns: the save buffer, the scheduled tide (the scene's: unchanged), the input
    released, and every active player's view record as the scene's view"""
    scratch = _scratch(pokes, shift)
    turn, tide = _word(scratch, G["turn_number"]), _word(scratch, G["tide"])
    schedule = bytearray(scratch[TIDE_SCHEDULE:TIDE_SCHEDULE + TIDE_SCHEDULE_TURNS])
    schedule[turn] = tide
    pokes.update({TIDE_SCHEDULE + shift: bytes(schedule), SKIP_REQUESTED + shift: word(0), SAVE_BUFFER + shift: long(SAVE_AREA),
                  LAST_KEY + shift: b"\0", MOUSE_BUTTONS + shift: b"\0"})
    for player in players:
        _keep_view(pokes, shift, player)


def _save_path(rng, shift, pokes, script):
    """a save asked for during the turn (SKIP_REQUESTED): batch 115's save dialog with the save disk already in, so
    neither prompt runs a round -- the game disk put back at the dialog's last input, so prompt_game_disk returns at
    once. The selector's waits have sites of their own, so its script does not depend on the loop's polls"""
    for pointer, bank, moved in MOVED_BANKS:          # off the staged files' window, which the save writes
        if bank in pokes:
            pokes[moved] = pokes.pop(bank)
            pokes[pointer + shift] = long(moved)
    if BANK not in pokes:
        pokes[BANK] = _bank(rng)
    pokes.update({SKIP_REQUESTED + shift: word(1), DIR_SPRITES + shift: long(BANK)})
    games = rng.sample(SAVE_GAMES, rng.choice((0, 1, 2, 5)))
    files = [(name, b"", GAME_FILE_BYTES + 16) for name in games]
    staged, handles = harness.stage_files([*files, (GAME_DISK_FILE, _noise(rng, 16))], absent=(GAME_DISK_FILE,))
    pokes.update(staged)                              # the game disk out, the save disk in: no prompt round
    dialog = selector_script(rng, shift, SAVE_COL8 * 8, DIALOG_Y, len(games), 1, ENDINGS)
    last = dialog[SCHEDULE][-1]
    back = {"pc": last["pc"], "nth": last["nth"], "addr": harness.fs_absent_flag(handles[GAME_DISK_FILE]), "width": 4, "value": 0}
    script.entries += dialog[SCHEDULE] + [back]
    script.sites |= {pc - shift for pc in dialog[WAIT_SITES]}


def _computer_round(rng, shift, n):
    """batch 97's computer turn (its n-th scenario) as the round's: every other active player a computer too (kinds 1-6
    but the sinker, whose victim must be an active human), each taking its turn on the same board; now and then the
    player's mountain-tank breach (computer_turn given the points less the penalty); the base held to COMPUTER_BASE_MAX
    (the fights' planning is slow in the original); None for a sinker's scene, or one
    whose astronef slots name another type of unit (batch 97's scene leaves some: in the game each is an astronef, and
    ai_astronefs_load_ore's loop never ends trying to load ore into a tank of the player's)"""
    pokes, (base, kind), player = computer_scene(rng, shift, n)
    scratch = _scratch(pokes, shift)
    if kind == AI_KIND_SINKER or any(_record(pokes, _word(scratch, PLAYER_ASTRONEF + 2 * p), TYPE) != ASTRONEF for p in range(1, 5)):
        return None
    kinds = bytearray(pokes[G["player_is_computer"] + shift])
    active = pokes[G["player_active"] + shift]
    players = [p for p in range(1, 5) if int.from_bytes(active[2 * p:2 * p + 2], "big")]
    for p in players:
        if p != player and int.from_bytes(kinds[2 * p:2 * p + 2], "big") in (0, AI_KIND_SINKER):
            kinds[2 * p:2 * p + 2] = word(rng.choice([k for k in range(1, KINDS + 1) if k != AI_KIND_SINKER]))
    pokes[G["player_is_computer"] + shift] = bytes(kinds)
    pokes[TERRAIN_TILES] = _tile_bank(rng, LOOK_TILES, 1)    # the tide banner's terrain: every tile of the three maps
    if rng.random() < BREACH_SHARE and not _breach(rng, pokes, shift, player):
        return None
    _round(pokes, shift, players)
    args = [min(base, COMPUTER_BASE_MAX)]
    if _settle_every(rng, shift, pokes, args, name="play_turn", extra_sites={SELECT_POLL_PC + shift},
                     max_insns=ROUND_INSNS) is None:
        return None
    return args, pokes


ROUND_INSNS = 4_000_000_000                         # a whole round: the cases' cap


@case("play_turn", count=48, poison=False, max_insns=ROUND_INSNS, shards=8)
def play_turn(rng, shift):
    scenarios = count()
    for n in count():
        if shift:
            return
        if n % COMPUTER_EVERY == COMPUTER_EVERY - 1:   # a sinker's scene is drawn again, from the next scenario
            made = None
            while made is None:
                made = _computer_round(rng, shift, next(scenarios))
            yield made
            continue
        base, banked, owned = rng.randrange(0, 16), rng.choice(BANKED), rng.choice((1, 1, 2, 3))
        breach = rng.random() < BREACH_SHARE
        points_base = max(0, base - PENALTY_POINTS) if breach else base
        tide_change = rng.random() < 0.25

        def points(rng, pokes, player):
            """one active player, a human, with its tables as human_turn reads them"""
            pokes[G["player_active"] + shift] = b"".join(word(int(p == player)) for p in range(5))
            _set_player_word(pokes, G["player_is_computer"] + shift, player, 0)
            for table, value in (("player_astronefs_owned", owned), ("saved_action_points", banked)):
                _set_player_word(pokes, G[table] + shift, player, value)
            return points_base + banked + (owned - 1) * 5

        save = rng.random() < SAVE_SHARE
        made = turn_script(rng, shift, points, LOOP_FIRST_POLL, 1 if save else 3)
        if made is None:
            continue
        pokes, script = made
        player = int.from_bytes(pokes[G["current_player"] + shift], "big")
        if breach and not _breach(rng, pokes, shift, player):
            continue
        _round(pokes, shift, [player])
        if save:
            _save_path(rng, shift, pokes, script)
        if tide_change:                                  # another tide than the current one: apply_tide's banner
            turn, tide = _word(_scratch(pokes, shift), G["turn_number"]), _word(_scratch(pokes, shift), G["tide"])
            schedule = bytearray(pokes[TIDE_SCHEDULE + shift])
            schedule[turn] = rng.choice([t for t in (0, 1, 2) if t != tide])
            pokes[TIDE_SCHEDULE + shift] = bytes(schedule)
        args = [base]
        if _settle(rng, pokes, shift, args, script, name="play_turn") is None:
            continue
        yield args, pokes
