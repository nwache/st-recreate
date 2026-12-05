"""Case generators for batch 4 (gfx, sound, platform, ai_script, scores, ai_tactics, combat, hex, landing, menu)."""
from recreate_kit.batch.cases import case
from world import (BARGE, BOARD_COLS, BOARD_ROWS, COL, COL2, HEXES, RECORD, ROW, ROW2, UNIT_TABLE, UNITS, G, long,
                   ore_number_record, word, world)

SCRATCH = 0x60000
OUT = 0x61000
COST_MAP = 0x62000
FONT = 0x64000
VALUES = 0x65000
MOUSE_BUTTONS, LAST_KEY, CONTERM = 0x2a19c, 0x2a198, 0x484
CLIP = 0x2a6e0
CLIP_ROWS = 0x27294
TEXT_FONT, AI_UNIT_VALUES = 0x2a604, 0x2babc


def _empty(name, count=10):
    def make(rng, shift):
        while True:
            yield [], {}
    case(name, count=count)(make)


_empty("nop_stub")
_empty("sfx_none")


@case("set_clip_y")
def set_clip_y(rng, shift):
    while True:
        yield [rng.randrange(-0x8000, 0x8000), rng.randrange(-0x8000, 0x8000)], {CLIP + shift: bytes(8)}


@case("set_clip_rows")
def set_clip_rows(rng, shift):
    while True:
        yield [rng.choice((0, 199, rng.randrange(-0x8000, 0x8000))) for _ in range(2)], {CLIP_ROWS + shift: bytes(8)}


@case("wait_input_released", count=40)
def wait_input_released(rng, shift):
    while True:                                          # released only: a press would never end here
        yield [], {MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0"}


@case("disable_keyclick_sv", count=40)
def disable_keyclick_sv(rng, shift):
    while True:
        yield [], {CONTERM: bytes([rng.randrange(256)])}


@case("find_own_turret_hex")
def find_own_turret_hex(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        player = rng.randrange(0, 5)
        hexes = []
        for _ in range(rng.randrange(8)):
            unit = rng.choice(state.turrets[rng.randrange(1, 5)] + [rng.randrange(1, UNITS)])
            hexes.append((state.records[unit][6], state.records[unit][7]))
        data = b"".join(word(c) + word(r) for c, r in hexes) + word(-1)
        yield [player, SCRATCH, OUT], {**pokes, SCRATCH: data, OUT: bytes(rng.randrange(256) for _ in range(4))}


@case("ai_best_target", count=40)
def ai_best_target(rng, shift):
    while True:
        costs = [rng.choice((32000, 32000, 32000, rng.randrange(0, 30), rng.randrange(-0x8000, 0x8000)))
                 for _ in range(HEXES)]
        costs[rng.randrange(HEXES)] = rng.randrange(0, 20)   # one reachable cell: the original is defined then
        hexes = [(rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)) for _ in range(rng.randint(1, 4))]
        yield [COST_MAP, SCRATCH, OUT, OUT + 8], {COST_MAP: b"".join(word(c) for c in costs),
                                                 SCRATCH: b"".join(word(c) + word(r) for c, r in hexes) + word(-1),
                                                 OUT: bytes(rng.randrange(256) for _ in range(12))}


@case("sort_scores")
def sort_scores(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        rows = b"".join(word(rng.randrange(5)) + b"".join(word(rng.choice((rng.randrange(6), rng.randrange(-50, 50))))
                                                           for _ in range(3)) for _ in range(5))
        yield [SCRATCH], {**pokes, SCRATCH: rows}


@case("score_count_units")
def score_count_units(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        pokes[G["game_over"] + shift] = word(rng.choice((0, 0, 0, 1)))
        yield [rng.choice((0, 1, 2, 3, 4, 0x102))], pokes


@case("ai_unit_value")
def ai_unit_value(rng, shift):
    while True:
        _, pokes = world(rng, shift)
        pokes[VALUES] = b"".join(word(rng.randrange(-50, 300)) for _ in range(0x100))
        pokes[AI_UNIT_VALUES + shift] = long(VALUES)
        yield [UNIT_TABLE + rng.randrange(1, UNITS) * RECORD], pokes


@case("in_fire_range", count=400)
def in_fire_range(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        col, row = rng.randrange(BOARD_COLS), rng.randrange(BOARD_ROWS)
        target = rng.choice((rng.randrange(0x31, 0x35), rng.randrange(1, UNITS), 0x30, 0x35))
        if rng.random() < 0.4:                       # a barge, shot at from near its SECOND hex: the `||` arm
            target = rng.randrange(0x31, 0x35)
            barge = state.records[target]
            col, row = barge[COL2] + rng.randrange(-3, 4), barge[ROW2] + rng.randrange(-3, 4)
        yield [UNIT_TABLE + rng.randrange(1, UNITS) * RECORD, col, row, target, col + rng.randrange(-4, 5),
               row + rng.randrange(-4, 5)], pokes


@case("can_fire_at", count=400)
def can_fire_at(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        shooter = rng.randrange(1, UNITS)
        col, row = state.records[shooter][COL] + rng.randrange(-4, 5), state.records[shooter][ROW] + rng.randrange(-4, 5)
        target = rng.choice((0, 0xf0, 0xf5, rng.randrange(1, UNITS), rng.randrange(0x31, 0x35)))
        near = [(unit, barge) for barge in state.units(unit_type=BARGE) for unit in range(1, UNITS)
                if abs(state.records[unit][COL] - state.records[barge][COL2]) <= 3
                and abs(state.records[unit][ROW] - state.records[barge][ROW2]) <= 3]
        if near and rng.random() < 0.4:              # a barge-type target whose SECOND hex the shooter is near
            shooter, target = rng.choice(near)
        yield [target, shooter, col, row, rng.choice((0, 1, 2, 3))], {**pokes, **ore_number_record(state)}


@case("hex_step_on_board", count=400)
def hex_step_on_board(rng, shift):
    while True:
        yield [rng.choice((0, 1, 35, 36, rng.randrange(-2, 40))), rng.choice((0, 1, 22, 23, rng.randrange(-2, 26))),
               rng.choice((0, 1, 2, 3, 4, 5, 6, -1))], {}


@case("place_initial_ore", count=60)
def place_initial_ore(rng, shift):
    while True:
        yield [], world(rng, shift)[1]


@case("fixup_font_glyphs", count=20)
def fixup_font_glyphs(rng, shift):
    while True:
        yield [], {FONT: bytes(rng.randrange(256) for _ in range(0x800)), TEXT_FONT + shift: long(FONT)}
