"""Case generators for batch 122: game_main, the game from its buffers to end_of_game.

game_main never returns: it plays turns 1-25 and end_of_game halts (the catalog's `stop`). A new game reaches the
halt only after the whole game, so every case ends at its own stop (cases.STOP, kit 7d22613). A new game's is
turn_landing's entry, the first turn. A loaded game's is the entry its turns start at; the tail's endings run on to
the turn-21 decision, a round's play_turn or end_of_game's entry (_tail_game); a load retried (_second_dialog) and a
failed copy check have their own. For a new game, everything before its stop runs: the panel rects, the dissolve
order and the tides (XBIOS Random), the game disk (toutspr.pak staged under its probe's spelling too, so
prompt_game_disk never prompts), the sprites, sounds and dir.spr loaded (the game's own files), every allocation,
the copy protection (batch 114's floppy reads: a pass, or a copy's failure), the game state reset, the set-up screen
(batch 121's script), the alliances, each player's records, the unit table and lists, the board and the ore.

The script is run once by the original before it is a case, as batch 121's are (gen_batch121._settle): one the
screen does not finish is dropped and a store that never came due is taken out. Host only (the set-up screen is).
"""
import harness
import catalog
import emu  # noqa: E402  (on the path once harness is imported)
from recreate_kit import project
from recreate_kit.batch.cases import HW_SEED, PSG_SEED, SCHEDULE, STOP, WAIT_SITES, case
from gen_batch14 import EMBLEM_BANK, _noise
from gen_batch23 import _scene
from gen_batch38 import FRONT as FLIP_FRONT, SCREEN_BACK, SCREEN_FRONT, SWAP_VBL_WAIT_PC, _flip
from gen_batch114 import _protection
from gen_batch84 import BANNER_FRAMES, _question, _store
from gen_batch75 import ANSWER_Y, STAY_X, TAKE_OFF_X
from gen_batch77 import TAKE_OFF_SAMPLE_WAIT_PC
from gen_batch60 import SAMPLE_PLAYING
from gen_batch58 import _mfp
from gen_batch59 import CUT_WAIT_PC
from gen_batch120 import LOOP_FIRST_POLL
from gen_batch115 import GAME_DISK_FILE
from gen_batch38 import SELECT_POLL_PC
from gen_batch112 import SAVE_GAMES, selector_script, KEY_PC
from gen_batch113 import DIALOG_Y, SAVE_COL8
from gen_batch121 import (BIN, EMBLEM_FILE_BUFFER, EMBLEM_FILE_FIRST, EMBLEM_SPRITE, LAST_KEY, MOUSE_BUTTONS, MOUSE_X, PAK_BUFFER, PAK_SCREEN_BUFFER,
                          SCREEN_FILES, SETUP_LEAVE_PC, _emblem_file, _script)
from world import long, word

GAME_FILES = (("toutspr.PAK", "TOUTSPR.PAK"), ("maree.PAK", "MAREE.PAK"), ("sonful.PAK", "SONFUL.PAK"),
              ("dir.spr", "DIR.SPR"))                # load_sprites', load_sounds' and game_main's own, as opened
TURN_LANDING_PC = 0x102f0                             # a new game's stop: the first turn's entry
SETUP_ENTRY = 0x1d81e                                 # player_setup_screen: the heap as the set-up screen finds it
TURN_DEPLOYMENT_PC, PLAY_TURN_PC, TAKE_OFF_DECISION_PC = 0x10480, 0x105e2, 0x10fb6
END_OF_GAME_PC = 0x25e88                              # the tail's stop: GAME_OVER set, the scores next
TAKE_OFF_DECISION_TURN, LAST_TURN = 21, 25
TIMER_EVENT = 0x2ae34
RESET_GAME_STATE_PC = 0x1096a                         # a failed check's stop: the reset would write over the vectors
FAILED_CHECKS = 2
# a loaded game's saved turn and the entry its turns stop at: turn 1 the landing, 2 the deployment, 21 the take-off
# decision, any other the first play_turn (0 is the switch's entry 0, to the loop; 0xffff takes its unsigned `bcc`)
LOADED_TURNS = (1, 2, 3, 4, 5, 13, 20, 21, 22, 25, 0, 0xffff)
LOADED_STOPS = {1: 0x102f0, 2: TURN_DEPLOYMENT_PC, 21: TAKE_OFF_DECISION_PC}
SAVED_GAMES = ("PROBLEM1.FUL", "PROBLEM2.FUL")       # the disk's two saved games, transfer_game_file's 7410 bytes
SAVED_TURN = 2                                        # the turn word's offset in the file (after NUM_PLAYERS)
# transfer_game_file's parts: PLAYER_KIND's words at 200; the packed state after the emblem bank (210 + 0x820), and in
# it walk_game_state's first variable, PLAYER_ACTIVE
SAVED_KIND, SAVED_ACTIVE = 200, 210 + 0x820
MAX_PLAYERS = 4
LEFT = 1
FIRST_PRESS_POLLS = 2                                 # the first wait_for_press's polls: nothing down, then the press
RETRY_PROBE_INSNS = 60_000_000                        # a cancelled load's run, to the second wait_for_press's spin
NEW_GAME_INSNS = 200_000_000                          # the loads, the set-up screen, the board (~30M used)
LONG_INSNS = 400_000_000                              # LONG_ENDINGS' 18 rounds (~150M used): the function's cap
LOADING_SAVED_GAME = 0x295f2
# the screens moved clear of the heap (from 0x58000; the loads take it to ~0x95000, and the decompressor's tables are
# the back screen's first bytes) and of the staged files (from 0xc0000, ~0x2c000 of them), above the set-up screen's
# unpack buffer at PAK_BUFFER (0xa0000)
BACK, FRONT = 0xa8000, 0xb0000
SCREEN_BYTES = 32000
# start_game's record (game_main's caller): a one-tile bank, HEX_OVERLAY_BANK, that draw_terrain draws over every hex
# while the overlay is on (a loaded game's may be): its count and size, then init_settings_record's tile (16x32, 10)
HEX_OVERLAY_BANK, OVERLAY_RECORD = 0x2ab56, 0xb9000
OVERLAY_HEADER = long(4) + bytes([1, 0x20])
OVERLAY_RECORD_BYTES, OVERLAY_TILE_COLOUR = 0x108, 10
FILE_EVERY = 4                                        # gen_batch121's: its script takes an emblem file at n % 4 == 0


def _start_game(pokes, shift):
    """what game_main's callers leave: main's full-screen buffer (PAK_SCREEN_BUFFER: the terrain is drawn there, the
    set-up screen unpacks into it) and start_game's overlay bank, its tile made by init_settings_record (the verified
    C, on a scratch image)"""
    scratch = harness.candidate_image(harness.make_image())
    harness._lib.init_settings_record(scratch, OVERLAY_RECORD + len(OVERLAY_HEADER), OVERLAY_TILE_COLOUR)
    tile = bytes(scratch)[OVERLAY_RECORD + len(OVERLAY_HEADER):OVERLAY_RECORD + OVERLAY_RECORD_BYTES]
    pokes.update({HEX_OVERLAY_BANK + shift: long(OVERLAY_RECORD), OVERLAY_RECORD: OVERLAY_HEADER + tile,
                  PAK_SCREEN_BUFFER + shift: long(PAK_BUFFER)})


def _protection_seeds(rng, shift, passing=True):
    """batch 114's floppy reads, drawn until the check passes (or fails), as the original's check answers them: a
    failed check clears the AI buffers' pointers, and game_main's reset then writes through them over the vectors"""
    for _, pokes in _protection(rng, shift):
        image = harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)})
        _, _, out = emu.run(image, catalog.BY_NAME["copy_protection_check_sv"].entry,
                            dict(project.current().batch.entry_regs), max_insns=4_000_000,
                            hw_seed=pokes[HW_SEED], psg_seed=pokes[PSG_SEED])
        if (out["d0"] & 0xffff == 0) == passing:
            return pokes


def _files(rng, setup):
    files = [(name, (BIN / disk).read_bytes()) for name, disk in GAME_FILES + SCREEN_FILES]
    files.append((GAME_DISK_FILE, _noise(rng, 16)))   # prompt_game_disk's probe spells it in lower case
    if setup.selector:
        files += [(name, _emblem_file(rng, name)) for name in setup.selector[0]]
    staged, _ = harness.stage_files(files)
    return staged


def _emblem_block(pokes, shift):
    """batch 121's stale emblem header, where the emblem file's block lands here: past every block game_main and the
    loads took (a cancelled file still has its emblem copied from the block, and a random header overruns the stack).
    The original's heap pointer at the set-up screen's entry, from a run to there"""
    image = harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)})
    try:
        emu.run(image, catalog.BY_NAME["game_main"].entry, dict(project.current().batch.entry_regs),
                stop_pc=SETUP_ENTRY + shift, max_insns=NEW_GAME_INSNS, hw_seed=pokes.get(HW_SEED),
                psg_seed=pokes.get(PSG_SEED))
    except RuntimeError:
        return
    pokes[emu._LIB.osh_heap() + EMBLEM_FILE_FIRST] = EMBLEM_SPRITE


def _original_arrivals(pokes, schedule, sites, stop):
    """the original's arrivals at each site under the script, to the case's stop (the oracle, not the C: a mutant must
    not shape its own cases), or None when it does not get there -- a store that never came due is let through"""
    image = harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)})
    try:
        _, _, out = emu.run(image, catalog.BY_NAME["game_main"].entry, dict(project.current().batch.entry_regs),
                            stop_pc=stop, max_insns=NEW_GAME_INSNS, schedule=schedule, wait_sites=sites,
                            hw_seed=pokes.get(HW_SEED), psg_seed=pokes.get(PSG_SEED))
        return list(out["sched_site_arrivals"]) if out["final_pc"] == stop else None
    except RuntimeError as refusal:                    # let through only a store that never came due, alone
        if "never came due" not in str(refusal) or "did not reach" in str(refusal) or "has no model" in str(refusal):
            return None
    return [emu._LIB.osh_sched_site_arrivals(i) for i in range(len(sites))]


def _settle(rng, shift, pokes, setup, stop):
    """the swaps' tick; the original says whether the run gets to its stop and which stores came due"""
    _flip(rng, shift, pokes, ticking=True, schedule=setup.entries)
    pokes[FRONT] = pokes.pop(FLIP_FRONT)
    pokes.update({SCREEN_FRONT + shift: long(FRONT), SCREEN_BACK + shift: long(BACK), BACK: _noise(rng, SCREEN_BYTES)})
    base = pokes[SCHEDULE]
    sites = sorted({e["pc"] for e in base} | {pc + shift for pc in setup.arrivals} | {SWAP_VBL_WAIT_PC + shift}
                   | set(setup.selector[1] if setup.selector else ()))
    if len(sites) > 16 or len(base) > emu.SCHED_MAX:
        return None
    arrivals = _original_arrivals(pokes, base, sites, stop)
    if arrivals is None:
        return None
    polls = dict(zip(sites, arrivals))
    if not polls[SETUP_LEAVE_PC + shift]:             # the set-up screen never ended
        return None
    reached = {pc for pc, count in polls.items() if count}
    pokes[SCHEDULE] = [e for e in base if (e.get("every") or e["nth"] <= polls[e["pc"]]) and e["pc"] in reached]
    pokes[WAIT_SITES] = sorted(reached)
    return pokes


def _new_game(rng, shift, n):
    """a new game to turn_landing's entry, or None when the original does not get there"""
    setup = _script(rng, shift, n * FILE_EVERY + 1)   # never one of batch 121's emblem-file scripts by design
    _, pokes = _scene(rng, shift)
    pokes.update(_files(rng, setup))
    pokes.update(_protection_seeds(rng, shift))
    _start_game(pokes, shift)
    pokes.update({EMBLEM_BANK: _noise(rng, 0x820),
                  EMBLEM_FILE_BUFFER + shift: long(rng.randrange(1 << 32)), LOADING_SAVED_GAME + shift: b"\0\0",
                  LAST_KEY + shift: b"\0", MOUSE_BUTTONS + shift: b"\0", MOUSE_X + shift: long(0),
                  harness.OS_RANDOM_VALUE: long(rng.randrange(1 << 24))})
    _emblem_block(pokes, shift)
    stop = TURN_LANDING_PC + shift
    if _settle(rng, shift, pokes, setup, stop) is None:
        return None
    pokes[STOP] = stop
    return pokes


def _saved_game(rng, turn, alone=None):
    """one of the disk's saved games, its turn word made `turn`; `alone`: that player the only active one, a human"""
    data = bytearray((BIN / rng.choice(SAVED_GAMES)).read_bytes())
    data[SAVED_TURN:SAVED_TURN + 2] = turn.to_bytes(2, "big")
    if alone:
        for player in range(MAX_PLAYERS + 1):
            data[SAVED_ACTIVE + 2 * player:SAVED_ACTIVE + 2 * player + 2] = word(int(player == alone))
        data[SAVED_KIND + 2 * alone:SAVED_KIND + 2 * alone + 2] = word(0)
    return bytes(data)


def _run_original(pokes, insns):
    """the original's run of the case to its stop: its outputs, or None when refused (capped, a store never due)"""
    image = harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)})
    try:
        _, _, out = emu.run(image, catalog.BY_NAME["game_main"].entry, dict(project.current().batch.entry_regs),
                            stop_pc=pokes[STOP], max_insns=insns, schedule=pokes[SCHEDULE],
                            wait_sites=pokes[WAIT_SITES], hw_seed=pokes.get(HW_SEED), psg_seed=pokes.get(PSG_SEED))
    except RuntimeError:
        return None
    return out


def _reaches_stop(pokes, insns=NEW_GAME_INSNS // 4):
    """the original's run gets to the case's stop (a selector script that cancels, say, has game_main ask for the save
    disk again and wait for a press the script never makes)"""
    out = _run_original(pokes, insns)
    return out is not None and out["final_pc"] == pokes[STOP]


def _loaded_game(rng, shift, turn, alone=None, retry=False):
    """a saved game loaded (the save disk asked for, a press, the selector picking one of the staged games, every
    one saved at `turn`, `alone` its only player if set), the board set up, to the entry its turns start at.
    `retry`: the first selector cancelled, so the disk is asked for again (_second_dialog)"""
    _, pokes = _scene(rng, shift)
    games = rng.sample(SAVE_GAMES, rng.randint(1, 4))
    files = [(name, (BIN / disk).read_bytes()) for name, disk in GAME_FILES]
    files += [(GAME_DISK_FILE, _noise(rng, 16))] + [(name, _saved_game(rng, turn, alone)) for name in games]
    staged, _ = harness.stage_files(files)
    pokes.update(staged)
    pokes.update(_protection_seeds(rng, shift))
    _start_game(pokes, shift)
    pokes.update({LOADING_SAVED_GAME + shift: b"\0\1", LAST_KEY + shift: b"\0", MOUSE_BUTTONS + shift: b"\0",
                  MOUSE_X + shift: long(0), harness.OS_RANDOM_VALUE: long(rng.randrange(1 << 24))})
    dialog = selector_script(rng, shift, SAVE_COL8 * 8, DIALOG_Y, len(games), 0, ("cancel",) if retry else ("ok",))
    # wait_for_press: nothing down at its first poll, a left press at its second, let go at the selector's first key
    # poll (listed first, so a click the selector stores there wins)
    press = [{"pc": SELECT_POLL_PC + shift, "nth": 2, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": LEFT},
             {"pc": KEY_PC + shift, "nth": 1, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0}]
    _flip(rng, shift, pokes, ticking=True, schedule=press + dialog[SCHEDULE])
    pokes[FRONT] = pokes.pop(FLIP_FRONT)
    pokes.update({SCREEN_FRONT + shift: long(FRONT), SCREEN_BACK + shift: long(BACK), BACK: _noise(rng, SCREEN_BYTES)})
    pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | set(dialog[WAIT_SITES]) | {SELECT_POLL_PC + shift})
    pokes[STOP] = LOADED_STOPS.get(turn, PLAY_TURN_PC) + shift
    if retry:
        _second_dialog(rng, shift, pokes, len(games))
    return pokes


def _site_arrivals(pokes, insns):
    """the original's arrivals at each of the case's wait sites, where its run stops or is capped"""
    _run_original(pokes, insns)
    return {pc: emu._LIB.osh_sched_site_arrivals(i) for i, pc in enumerate(pokes[WAIT_SITES])}


def _second_dialog(rng, shift, pokes, games):
    """after a cancelled selector, the save disk asked for again: its wait_for_press (whatever the cancel left down let
    go at its first poll, a left press at its second) and a selector that loads, each store past the first dialog's
    arrivals at its site (the original's run, which then spins in that second wait_for_press)"""
    before = _site_arrivals(pokes, RETRY_PROBE_INSNS)
    press = FIRST_PRESS_POLLS                         # the selector polls only its own sites
    dialog = selector_script(rng, shift, SAVE_COL8 * 8, DIALOG_Y, games, 0, ("ok",))
    for entry in dialog[SCHEDULE]:
        entry["nth"] += before[entry["pc"]]
    pokes[SCHEDULE] = pokes[SCHEDULE] + [
        {"pc": SELECT_POLL_PC + shift, "nth": press + 1, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0},
        {"pc": SELECT_POLL_PC + shift, "nth": press + 1, "addr": LAST_KEY + shift, "width": 1, "value": 0},
        {"pc": SELECT_POLL_PC + shift, "nth": press + 2, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": LEFT},
        {"pc": KEY_PC + shift, "nth": before[KEY_PC + shift] + 1, "addr": MOUSE_BUTTONS + shift, "width": 1, "value": 0},
    ] + dialog[SCHEDULE]


def _select_polls(pokes, shift):
    """the original's arrivals at poll_select_input's site up to the case's stop, None when it does not get there"""
    out = _run_original(pokes, NEW_GAME_INSNS)
    if out is None or out["final_pc"] != pokes[STOP]:
        return None
    return dict(zip(pokes[WAIT_SITES], out["sched_site_arrivals"]))[SELECT_POLL_PC + shift]


def _tail_game(rng, shift, ending):
    """a loaded game with one human left, past the entry batch 122's loaded cases stop at: the turn-21 decision (the
    player takes off, so nobody stays and the game ends; or stays, to the round), or a round at turn 20 (to the
    decision), 25 (past the last turn, to end_of_game) or 24 (then 25, then end_of_game). The script continues the load's polls at poll_select_input's
    site, which the original counts first"""
    turn = {"leave": TAKE_OFF_DECISION_TURN, "stay": TAKE_OFF_DECISION_TURN, "round3": 3, "round4": 4, "round20": 20,
            "round24": LAST_TURN - 1, "round25": LAST_TURN}[ending]
    pokes = _loaded_game(rng, shift, turn, alone=rng.choice((1, 2)))
    mfp = _mfp(rng, shift)                            # the samples' MFP set-up, beside the protection's floppy reads
    pokes[HW_SEED] = {**mfp.pop(HW_SEED), **pokes[HW_SEED]}
    pokes.update(mfp)
    polls = _select_polls(pokes, shift)
    if polls is None:
        return None
    # the selector's last click is still down: let go at the release wait's poll, the first after the load's
    stores = [_store(shift, SELECT_POLL_PC, polls + 1, MOUSE_BUTTONS, 0), _store(shift, SELECT_POLL_PC, polls + 1, LAST_KEY, 0)]
    if ending.startswith("round"):                    # wait_select_released's poll, the banner's, then the loop's first
        several = turn in (3, 4, LAST_TURN - 1)
        # several rounds (from 3 or 4 to 20, or 24 and 25): a repeating entry fires at every nth arrival (nth, 2 nth,
        # ...), so each later firing falls past the next round's release wait and banner (nth > LOOP_FIRST_POLL) and
        # ends its loop -- the original's run checks it; and each round's first sound cuts the last one's at once
        repeat = {"every": True, "store": True} if several else {}
        stores.append({**_store(shift, SELECT_POLL_PC, polls + LOOP_FIRST_POLL + rng.choice((0, 1, 3)), TIMER_EVENT, 1, 2),
                       **repeat})
        if several:
            stores.append({"pc": CUT_WAIT_PC + shift, "nth": 1, "addr": SAMPLE_PLAYING + shift, "width": 2, "value": 0, **repeat})
        stop = END_OF_GAME_PC if turn >= LAST_TURN - 1 else TAKE_OFF_DECISION_PC
    else:                                             # batch 84's: the release wait (the pointer moved), the banner, the question
        poll = polls + 1
        x = TAKE_OFF_X if ending == "leave" else STAY_X
        stores += [_store(shift, SELECT_POLL_PC, poll, MOUSE_X, x, 2), _store(shift, SELECT_POLL_PC, poll, MOUSE_X + 2, ANSWER_Y, 2)]
        poll = _question(rng, shift, stores, poll + BANNER_FRAMES, ending == "leave")
        if ending == "leave":                         # the second round: release, banner, the take-off's sample
            stores.append(_store(shift, SELECT_POLL_PC, poll + 1, MOUSE_BUTTONS, 0))
            stores.append(_store(shift, TAKE_OFF_SAMPLE_WAIT_PC, 1 + rng.choice((0, 1, 3)), SAMPLE_PLAYING, 0, 2))
        stop = END_OF_GAME_PC if ending == "leave" else PLAY_TURN_PC
    pokes[SCHEDULE] = pokes[SCHEDULE] + stores
    pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | {e["pc"] for e in stores})
    pokes[STOP] = stop + shift
    return pokes


def _failed_check(rng, shift):
    """the copy protection failing: the AI buffers' pointers cleared, the case stopped before the reset"""
    _, pokes = _scene(rng, shift)
    staged, _ = harness.stage_files([(name, (BIN / disk).read_bytes()) for name, disk in GAME_FILES]
                                    + [(GAME_DISK_FILE, _noise(rng, 16))])
    pokes.update(staged)
    pokes.update(_protection_seeds(rng, shift, passing=False))
    _start_game(pokes, shift)
    pokes.update({harness.OS_RANDOM_VALUE: long(rng.randrange(1 << 24)), STOP: RESET_GAME_STATE_PC + shift})
    return pokes


NEW_GAMES = 8
ENDINGS = ("leave", "stay", "round20", "round24", "round25")   # _tail_game's
LONG_ENDINGS = ("round3", "round4")                   # ...played on to turn 21: one case each (18 rounds)
TAIL_CASES = 2                                        # per ending
RETRY_TURNS = (1, 3, 13, 22)                          # a load retried, then the turns as LOADED_TURNS' cases


@case("game_main", count=NEW_GAMES + 2 * len(LOADED_TURNS) + FAILED_CHECKS + TAIL_CASES * len(ENDINGS) + len(RETRY_TURNS)
      + len(LONG_ENDINGS), poison=False, max_insns=LONG_INSNS, shards=2)
def game_main(rng, shift):
    """the new games first, then two loaded games at each of LOADED_TURNS, then the failed checks, then TAIL_CASES of
    each of the tail's ENDINGS, then a retried load at each of RETRY_TURNS, then the LONG_ENDINGS. Every case is settled
    by a run of the original on an image at the Ghidra addresses (_original_arrivals): drawn at shift 0 only"""
    if shift:
        return
    made = 0
    for n in range(1 << 30):
        if made == NEW_GAMES:
            break
        pokes = _new_game(rng, shift, n)
        if pokes is not None:
            made += 1
            yield [], pokes
    for turn in LOADED_TURNS * 2:
        while not _reaches_stop(pokes := _loaded_game(rng, shift, turn)):
            pass
        yield [], pokes
    for _ in range(FAILED_CHECKS):
        yield [], _failed_check(rng, shift)
    for ending in ENDINGS * TAIL_CASES:
        while not (pokes := _tail_game(rng, shift, ending)) or not _reaches_stop(pokes, NEW_GAME_INSNS):
            pass
        yield [], pokes
    for turn in RETRY_TURNS:
        while not _reaches_stop(pokes := _loaded_game(rng, shift, turn, retry=True)):
            pass
        yield [], pokes
    for ending in LONG_ENDINGS:
        while not (pokes := _tail_game(rng, shift, ending)) or not _reaches_stop(pokes, LONG_INSNS):
            pass
        yield [], pokes
