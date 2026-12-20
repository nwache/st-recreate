"""Case generators for the editor's sixth batch: load_emblem and save_emblem, the *.EMB dialogs over file_selector.

The selector is FULL.PRG's library routine (the game's C serves the editor's copy), so its cases are FULL.PRG's
script (test/input_script.selector_script: rounds of keys and clicks, then OK, cancel or a typed name given up),
moved to EMBLEMES.TOS by the splice's own address map (atari/splice/target.py): each wait site to the same offset in
the editor's copy of its routine, each input byte to the editor's global of the same name. A case stages a few *.EMB
files (the original's FLAG001.EMB, noise of an emblem file's length, shorter, longer, empty) and a few others.

load_emblem reads the picked file into emblem_bank. Its READ ERROR is reached by taking the listed files away
(harness.fs_absent_flag) at the selector's last round, after it listed them: load_file's Fopen then fails, and
show_message_wait shows the message (its swap through the trap #5 handler, a release and a press scheduled).
save_emblem first asks for the save disk (gen_emblem4's prompt, 0-2 rounds), then writes the emblem and its name to
the picked file (staged with room). Its WRITE ERROR is not reached: the OS model refuses a failing Fcreate or
Fwrite as unmodeled (it has no basis for a disk error), and every name the selector offers is a staged file. A typed
name is not offered either (the model would refuse creating a file it never staged): "give up" types one and Esc's.
"""
import functools
import sys
from pathlib import Path

import harness
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from world import long, word
from input_script import KEY_PC, LAST_KEY, MOUSE_BUTTONS, MOUSE_X, selector_run
from gen_emblem4 import _noise, _screens, disk_prompt

BIN = Path(__file__).resolve().parents[3] / "bin"
SPLICE = Path(__file__).resolve().parents[2] / "atari" / "splice"
EMBLEM_BANK, EMBLEM_NAME = 0x1571e, 0x15610
EMBLEM_BLOCK, EMBLEM_BLOCK_BYTES = 0xd0000, 0x400   # emblem_bank's block (600 bytes; its low word 0: a pointer tested as a word fails) and noise past it
DIR_BANK = 0xb4000                                  # dir.spr, the selector's window
DIR_SPRITES = 0x2ad4a                               # FULL.PRG's dir_sprites, moved as the rest
EMBLEM_FILE_BYTES, EMBLEM_NAME_BYTES = 0x222, 0x20
DIALOG_COL8, DIALOG_Y = 5, 0x18                     # the editor's two calls' window
EMBLEMS = ("AIGLE.EMB", "LION.EMB", "ROSE.EMB", "TETE.EMB", "X.EMB", "SOLEIL.EMB")
OTHERS = ("TOUTSPR.PAK", "README", "GAME1.FUL")
ENDINGS = ("ok", "ok", "ok", "cancel", "give up")
# show_message_wait (FULL.PRG's addresses, moved as the selector's): its two waits, swap_screens' trap #5 handler, its
# wait for the VBL and its flag
BUTTONS_UP_WAIT_PC, BUTTONS_DOWN_WAIT_PC = 0x1ec86, 0x1ec8e
SWAP_HANDLER, SWAP_VBL_WAIT_PC, SWAP_WAIT_FLAG = 0x26a7e, 0x26ad2, 0x2a25c
TRAP5_VECTOR, FRCLOCK = 0x94, 0x466


@functools.cache
def _address_map():
    """the splice's map, FULL.PRG's addresses to EMBLEMES.TOS's (imported when a case is drawn: the suites that
    draw them have target.py loaded, with the editor's profile)"""
    if str(SPLICE) not in sys.path:
        sys.path.insert(0, str(SPLICE))
    import target
    return target.EMBLEMES.address_map()


def moved(address):
    """FULL.PRG's `address` in EMBLEMES.TOS: the global of the same name, else the same offset in the same routine"""
    ours = _address_map().placed(address)
    assert ours is not None, f"{address:#x}: EMBLEMES.TOS has no counterpart"
    return ours


def editor_selector(rng, shift, count, mode):
    """selector_run's run over `count` listed files, moved to the editor: (its entries, its sites, the buttons still
    down at its end, whether it returns a listed name). The selector's first read clears what the disk prompt before
    it left held"""
    script, picked = selector_run(rng, 0, DIALOG_COL8 * 8, DIALOG_Y, count, mode, ENDINGS)
    entries = script[SCHEDULE]
    first = {e["addr"] for e in entries if e["pc"] == KEY_PC and e["nth"] == 1}
    entries = [{"pc": KEY_PC, "nth": 1, "addr": address, "width": 1, "value": 0}
               for address in (LAST_KEY, MOUSE_BUTTONS) if address not in first] + entries
    buttons = next((e["value"] for e in reversed(entries) if e["addr"] == MOUSE_BUTTONS), 0)
    return ([{**e, "pc": moved(e["pc"]) + shift, "addr": moved(e["addr"]) + shift} for e in entries],
            [moved(pc) + shift for pc in script[WAIT_SITES]], buttons, picked)


def _emblem_data(rng):
    """an emblem file's bytes: the original's, noise of its length, shorter, longer (past the bank), or none"""
    kind = rng.choice(("flag", "noise", "noise", "short", "long", "empty"))
    if kind == "flag":
        return (BIN / "FLAG001.EMB").read_bytes()
    length = {"noise": EMBLEM_FILE_BYTES, "short": rng.randrange(1, EMBLEM_FILE_BYTES), "long": 0x240, "empty": 0}[kind]
    return _noise(rng, length)


def _dialog(rng, shift):
    """what the dialogs read beside gen_emblem4's screens: dir.spr, the emblem's block, the pointer somewhere"""
    return {moved(DIR_SPRITES) + shift: long(DIR_BANK), DIR_BANK: (BIN / "DIR.SPR").read_bytes(),
            EMBLEM_BANK + shift: long(EMBLEM_BLOCK), EMBLEM_BLOCK: _noise(rng, EMBLEM_BLOCK_BYTES),
            moved(MOUSE_X) + shift: word(rng.randrange(320)) + word(rng.randrange(200))}


def _message_wait(rng, shift, buttons):
    """show_message_wait's run: its swap (the handler in the trap #5 vector, the VBL moving FRCLOCK), the button
    the selector's last click left down let go, then a press; (entries, sites, pokes)"""
    clock, down = rng.randrange(1 << 32), rng.randrange(1, 4)
    entries = [{"pc": moved(SWAP_VBL_WAIT_PC) + shift, "nth": rng.choice((1, 1, 2)), "addr": FRCLOCK + 3, "width": 1,
                "value": (clock + 1) & 0xff}]
    if buttons:
        entries.append({"pc": moved(BUTTONS_UP_WAIT_PC) + shift, "nth": rng.choice((1, 1, 2)),
                        "addr": moved(MOUSE_BUTTONS) + shift, "width": 1, "value": 0})
    entries.append({"pc": moved(BUTTONS_DOWN_WAIT_PC) + shift, "nth": rng.choice((1, 1, 2, 4)),
                    "addr": moved(MOUSE_BUTTONS) + shift, "width": 1, "value": down})
    sites = [moved(pc) + shift for pc in (SWAP_VBL_WAIT_PC, BUTTONS_UP_WAIT_PC, BUTTONS_DOWN_WAIT_PC)]
    pokes = {TRAP5_VECTOR: long(moved(SWAP_HANDLER) + shift), FRCLOCK: long(clock),
             moved(SWAP_WAIT_FLAG) + shift: word(rng.randrange(1 << 16)) * 2}
    return entries, sites, pokes


def _files(rng, room=0):
    """(the *.EMB names listed, the staged files: those and a few others), each with `room` to grow to"""
    emblems = rng.sample(EMBLEMS, rng.choice((0, 1, 2, 4, 5, rng.randint(1, 6))))
    files = [(name, _emblem_data(rng)) for name in emblems] + [(name, b"\0" * 16) for name in rng.sample(OTHERS, rng.randint(0, 2))]
    return emblems, [(name, data, max(room, len(data))) for name, data in files]


def load_dialog(rng, shift, emblems, handles):
    """load_emblem's dialog over the listed `emblems` (staged with `handles`): the selector's run and, on half the runs
    that return a name, the files taken away at its last round, so READ ERROR shows; (entries, sites, pokes)"""
    entries, sites, buttons, picked = editor_selector(rng, shift, len(emblems), 0)
    pokes = {}
    if picked and rng.random() < 0.5:                  # taken away at the last round: Fopen fails, READ ERROR
        key_pc = moved(KEY_PC) + shift
        last = max(e["nth"] for e in entries if e["pc"] == key_pc)
        entries += [{"pc": key_pc, "nth": last, "addr": harness.fs_absent_flag(handles[name]), "width": 4,
                     "value": 1} for name in emblems]
        more, more_sites, pokes = _message_wait(rng, shift, buttons)
        entries += more
        sites += more_sites
    return entries, sites, pokes


def held_after(entries, shift):
    """(last_key, mouse_buttons) as a run of `entries` (in the order they come due) leaves them"""
    def last(address):
        return next((e["value"] for e in reversed(entries) if e["addr"] == moved(address) + shift), 0)
    return last(LAST_KEY), last(MOUSE_BUTTONS)


@case("load_emblem", count=100, poison=False, max_insns=80_000_000)
def load_emblem(rng, shift):
    while True:
        pokes = {**_screens(rng, shift), **_dialog(rng, shift),
                 moved(MOUSE_BUTTONS) + shift: b"\0", moved(LAST_KEY) + shift: b"\0"}
        emblems, files = _files(rng)
        staged, handles = harness.stage_files(files)
        pokes.update(staged)
        entries, sites, more_pokes = load_dialog(rng, shift, emblems, handles)
        pokes.update(more_pokes)
        assert len(entries) <= 64 and len(set(sites)) <= 16
        pokes.update({SCHEDULE: entries, WAIT_SITES: sorted(set(sites))})
        yield [], pokes


@case("save_emblem", count=60, poison=False, max_insns=80_000_000)
def save_emblem(rng, shift):
    while True:
        emblems, files = _files(rng, room=EMBLEM_FILE_BYTES + 0x10)
        pokes = disk_prompt(rng, shift, 1, rng.choice((0, 0, 1, 2)), files)
        pokes.update(_dialog(rng, shift))           # the prompt's pokes hold the screens and what its last press left down
        name = bytes(rng.randrange(0x41, 0x5b) for _ in range(rng.randrange(0, 17)))
        pokes[EMBLEM_NAME + shift] = name + b"\0" + _noise(rng, EMBLEM_NAME_BYTES - len(name) - 1)
        entries, sites, _, _ = editor_selector(rng, shift, len(emblems), 1)
        pokes[SCHEDULE] = pokes[SCHEDULE] + entries
        pokes[WAIT_SITES] = sorted(set(pokes[WAIT_SITES]) | set(sites))
        assert len(pokes[SCHEDULE]) <= 64 and len(pokes[WAIT_SITES]) <= 16
        yield [], pokes
