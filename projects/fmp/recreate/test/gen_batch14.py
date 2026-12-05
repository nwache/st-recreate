"""Case generators for batch 14: the file and wait helpers on the TOS bindings."""
from pathlib import Path

import harness
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch12 import _state
from gen_misc import input_release_sites
from world import long, word

BIN = Path(__file__).resolve().parents[2] / "bin"
MOUSE_BUTTONS, LAST_KEY, SAMPLE_PLAYING, MUSIC_BLOCK, MUSIC_ON = 0x2a19c, 0x2a198, 0x2ab8a, 0x2bb48, 0x2baba
NAME, BUFFER, ENTRIES, SCREEN_BACK, TABLES = 0x50000, 0x51000, 0x7f000, 0x2ab70, 0x7e000
EMBLEM_SPRITES, SAVE_BUFFER = 0x2ad56, 0x2ad4e
EMBLEM_BANK, SAVE_AREA = 0x52000, 0x53000   # below gen_batch12._state's buffers (0x60000..)
UNLOAD_MUSIC_WAIT_PC = 0x26090                   # unload_music's wait for the current sample's end
GAME_FILE_BYTES = 2 + 2 + 26 + 10 + 30 + 128 + 2 + 10 + 0x820 + 0x1400   # transfer_game_file's parts
GAME_PARTS = {0x2abd4: 2, 0x2abd8: 2, 0x2abda: 26, 0x2abb4: 10, 0x2ab96: 30, 0x29124: 128, 0x2ae28: 2, 0x2ab8c: 10}


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


@case("wait_2s", count=3)
def wait_2s(rng, shift):
    while True:
        yield [], {}


@case("wait_click_or_4s", count=3, max_insns=2_000_000)
def wait_click_or_4s(rng, shift):
    while True:
        # nothing down, so the whole four seconds: a press already down keeps wait_input_released spinning, and
        # one arriving during the Vsyncs needs a scheduled store (STATUS.md: the early return is unpinned)
        yield [], {MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0", WAIT_SITES: sorted(input_release_sites(shift))}


@case("unload_music", count=10)
def unload_music(rng, shift):
    """the current sample already over, or still playing and ended by the Timer A interrupt's store (scheduled at the
    wait's re-read of SAMPLE_PLAYING after a few polls); the wait's site declared either way. The splice's cases
    (`shift`) only the first: the spliced C waits at another PC, where the store never comes due"""
    while True:
        playing = not shift and rng.random() < 0.5
        pokes = {SAMPLE_PLAYING + shift: word(int(playing)), MUSIC_BLOCK + shift: long(rng.randrange(1 << 32)),
                 MUSIC_ON + shift: bytes((rng.randrange(2),)), WAIT_SITES: [UNLOAD_MUSIC_WAIT_PC + shift]}
        if playing:
            pokes[SCHEDULE] = [{"pc": UNLOAD_MUSIC_WAIT_PC + shift, "nth": rng.randint(1, 5), "addr": SAMPLE_PLAYING + shift,
                                "width": 2, "value": 0}]
        yield [], pokes


@case("alloc_path_maps", count=3)
def alloc_path_maps(rng, shift):
    while True:
        yield [], {}


def _named(name):
    return {NAME: name.encode() + b"\0"}


@case("game_disk_present", count=5)
def game_disk_present(rng, shift):
    while True:
        pokes, _ = harness.stage_files([("toutspr.pak", _noise(rng, 16))])
        yield [], pokes


@case("load_file", count=30)
def load_file(rng, shift):
    while True:
        # past 64 KB the length is taken as its low word (the original's ext.l): a short read into a given buffer
        size = rng.choice((0, 1, rng.randrange(2, 400), rng.randrange(400, 3000), 0x10000 + rng.randrange(1, 200)))
        pokes, _ = harness.stage_files([("PROBLEM2.FUL", _noise(rng, size))])
        pokes.update(_named("PROBLEM2.FUL"))
        pokes[BUFFER] = _noise(rng, 64)
        yield [NAME, BUFFER if size > 0xffff else rng.choice((0, BUFFER))], pokes


PAK_FILES = ("CADRE.PAK", "ICONE.PAK", "MAREE.PAK", "GENERIC.PAK")


@case("load_pak_resource", count=8, max_insns=50_000_000)
def load_pak_resource(rng, shift):
    number = 0
    while True:
        file = PAK_FILES[number % len(PAK_FILES)]
        number += 1
        pokes, _ = harness.stage_files([(file, (BIN / file).read_bytes())])
        pokes.update(_named(file[:-len(".PAK")]))
        pokes.update({SCREEN_BACK + shift: long(TABLES), TABLES: _noise(rng, 1300), ENTRIES: _noise(rng, 64)})
        yield [NAME, ENTRIES], pokes


def _game(rng, shift, saving):
    pokes = {address + shift: _noise(rng, size) for address, size in GAME_PARTS.items()}
    pokes.update({EMBLEM_SPRITES + shift: long(EMBLEM_BANK), SAVE_BUFFER + shift: long(SAVE_AREA),
                  EMBLEM_BANK: _noise(rng, 0x820), SAVE_AREA: _noise(rng, 0x1400)})
    data = b"" if saving else _noise(rng, rng.choice((GAME_FILE_BYTES, rng.randrange(0, GAME_FILE_BYTES))))
    staged, _ = harness.stage_files([("SAVE1.FUL", data, GAME_FILE_BYTES + 16)])
    pokes.update(staged)
    pokes.update(_named("SAVE1.FUL"))
    return pokes


@case("save_game_file", count=8)
def save_game_file(rng, shift):
    while True:
        yield [NAME], _game(rng, shift, True)


@case("transfer_game_file", count=12)
def transfer_game_file(rng, shift):
    while True:
        saving = rng.random() < 0.5
        fns = (0x289ca, 0x28a3c) if saving else (0x289e6, 0x28a1a)
        yield [NAME, fns[0] + shift, fns[1] + shift], _game(rng, shift, saving)


@case("load_game_file", count=8)
def load_game_file(rng, shift):
    while True:
        pokes = {**_state(rng, shift), **_game(rng, shift, False)}   # the walker's variables, then the file's
        yield [NAME], pokes
