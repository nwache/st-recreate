"""Case generators for batch 31: two loaders, the overview, the mouse clamp, the file list page, firing."""
from pathlib import Path

import harness
from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from world import BOARD_COLS, BOARD_ROWS, COL, ROW, TYPE, PONTOON, UNIT_MAP, UNITS, long, word, world

BIN = Path(__file__).resolve().parents[2] / "bin"
SCREEN_BACK, PAK_SCREEN_BUFFER, TABLES, BUFFER = 0x2ab70, 0x2ab4c, 0x7e000, 0xa0000   # clear of _scene's bank (0x90000)
MOUSE_CLAMPED, MOUSE_X, MOUSE_BOX = 0x2a1a8, 0x2a1ac, 0x2a254
NAMES = 0x50000


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


def _pak(name, rng, shift):
    pokes, _ = harness.stage_files([(name, (BIN / name.upper()).read_bytes())])
    pokes.update({SCREEN_BACK + shift: long(TABLES), TABLES: _noise(rng, 1300)})
    return pokes


@case("load_sounds", count=1, max_insns=100_000_000)
def load_sounds(rng, shift):
    while True:
        yield [], _pak("sonful.PAK", rng, shift)


@case("load_cadre", count=2, max_insns=20_000_000)
def load_cadre(rng, shift):
    while True:
        yield [], _pak("cadre.PAK", rng, shift)


# poison=False: it saves SCREEN_BACK_PTR and writes it back, so the pass would invert the pointer the final
# copy then writes through (wrapped at 24 bits on the 68000, a wild write on the host)
@case("draw_overview", count=6, poison=False, max_insns=80_000_000)
def draw_overview(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        for pointer in (0x2b110, 0x2b1bc, 0x2b122):
            pokes[pointer + shift] = pokes[0x2b108 + shift]
        pokes.update({PAK_SCREEN_BUFFER + shift: long(BUFFER), BUFFER: _noise(rng, 32000), 0x2b1d0 + shift: word(rng.randrange(3))})
        yield [rng.choice((0, 1))], pokes


@case("clamp_mouse_position", count=60)
def clamp_mouse_position(rng, shift):
    while True:
        x0, y0 = rng.randrange(0, 100), rng.randrange(0, 100)
        box = word(x0) + word(y0) + word(rng.randrange(x0, 320)) + word(rng.randrange(y0, 200))
        if rng.random() < 0.3:                   # inverted (max < min): the max is tested on the value as it was
            box = word(200) + word(150) + word(100) + word(50)
        position = word(rng.randrange(-20, 340)) + word(rng.randrange(-20, 220))
        yield [], {MOUSE_CLAMPED + shift: bytes((rng.choice((0, 1, 0x80)),)), MOUSE_BOX + shift: box, MOUSE_X + shift: position}


@case("draw_file_list_page", count=40, max_insns=4_000_000)
def draw_file_list_page(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes[NAMES] = b"".join(bytes(rng.randrange(0x41, 0x5b) for _ in range(8)) + b".FU\0\0" for _ in range(12))
        first = rng.randrange(0, 8)
        yield [rng.randrange(0, 30), rng.randrange(0, 160), first, first + rng.randrange(-1, 6), NAMES], pokes


@case("fire_at_target", count=80, max_insns=30_000_000)
def fire_at_target(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        target = rng.randrange(1, UNITS)
        col, row = state.records[target][COL], state.records[target][ROW]
        if rng.random() < 0.2:                   # ore on a hex
            col, row, target = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS), rng.randrange(0xf0, 0x100)
        elif rng.random() < 0.4:                 # a pontoon, and on its hex nothing, ore (0xf0 too) or another unit
            pontoons = [u for u in range(1, UNITS) if state.records[u][TYPE] == PONTOON]
            target = rng.choice(pontoons or [target])
            col, row = state.records[target][COL], state.records[target][ROW]
            units = bytearray(pokes[UNIT_MAP])
            units[col * BOARD_ROWS + row] = rng.choice((0, 0xf0, rng.randrange(0xf1, 0x100), rng.randrange(1, UNITS)))
            pokes[UNIT_MAP] = bytes(units)
        yield [target, rng.randrange(1, UNITS), rng.randrange(1, UNITS), col, row], pokes
