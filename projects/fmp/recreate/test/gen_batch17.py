"""Case generators for batch 17: the resource loaders (the game's own .PAK files, staged)."""
from pathlib import Path

import harness
from recreate_kit.batch.cases import case
from world import long

BIN = Path(__file__).resolve().parents[2] / "bin"
SCREEN_BACK, PAK_SCREEN_BUFFER = 0x2ab70, 0x2ab4c
SCREEN, BUFFER = 0x90000, 0xa0000       # the back screen (its start lends the tables) and the unpack buffer
NAME = 0x50000
MUSIC_STEPS, MUSIC_STEPS_BYTES = 0x29f46, 0x2a126 - 0x29f46     # up to the order table that follows it


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


def _paks(*names):
    pokes, _ = harness.stage_files([(name, (BIN / name.upper()).read_bytes()) for name in names])
    return pokes


@case("load_sprites", count=2, max_insns=100_000_000)
def load_sprites(rng, shift):
    while True:
        pokes = _paks("toutspr.PAK", "maree.PAK")
        pokes.update({SCREEN_BACK + shift: long(SCREEN), SCREEN: _noise(rng, 2000)})
        yield [], pokes


@case("load_music", count=1, max_insns=200_000_000)
def load_music(rng, shift):
    while True:
        pokes = _paks("musique.PAK")
        # the whole step table non-zero first: the closing 0 lands where the program's DATA already holds 0. The back
        # screen (the decompressor's tables) above the music's block, which from heap_base 0x58000 reaches ~0x8c000
        pokes.update({SCREEN_BACK + shift: long(BUFFER), BUFFER: _noise(rng, 2000), MUSIC_STEPS + shift: b"\xa5" * MUSIC_STEPS_BYTES})
        yield [], pokes


SCREEN_FILES = ("ECRAN1.PAK", "FMPALET.PAK", "SELECT3.PAK", "BEST.PAK")


@case("show_pak_screen", count=4, max_insns=50_000_000)
def show_pak_screen(rng, shift):
    number = 0
    while True:
        name = SCREEN_FILES[number % len(SCREEN_FILES)]
        number += 1
        pokes, _ = harness.stage_files([(name, (BIN / name).read_bytes())])
        pokes.update({NAME: name.encode() + b"\0", SCREEN_BACK + shift: long(SCREEN), PAK_SCREEN_BUFFER + shift: long(BUFFER),
                      SCREEN: _noise(rng, 32000), BUFFER: _noise(rng, 64)})
        yield [NAME], pokes
