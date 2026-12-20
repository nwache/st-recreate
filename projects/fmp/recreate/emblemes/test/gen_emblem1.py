"""Case generators for the editor's first batch: undo (save_undo, restore_undo), a grid cell (draw_grid_cell)."""
from recreate_kit.batch.cases import case
from world import long, word

EMBLEM_BANK, UNDO_BANK = 0x1571e, 0x15722      # emblem_bank, undo_bank: the two 600-byte Malloc blocks' pointers
UNDO_BYTES = 0x202                             # what undo copies: the bank's offset word and its one sprite
BANK_BYTES = 600
EMBLEM, UNDO = 0x80000, 0x81000                # scratch: the two blocks


def _banks(rng, shift):
    """the two banks filled with noise, their pointers set: a copy of the wrong size or direction shows"""
    return {EMBLEM_BANK + shift: long(EMBLEM), UNDO_BANK + shift: long(UNDO),
            EMBLEM: bytes(rng.randrange(256) for _ in range(BANK_BYTES)),
            UNDO: bytes(rng.randrange(256) for _ in range(BANK_BYTES))}


@case("save_undo", count=20)
def save_undo(rng, shift):
    while True:
        yield [], _banks(rng, shift)


@case("restore_undo", count=20)
def restore_undo(rng, shift):
    while True:
        yield [], _banks(rng, shift)


SCREEN, SCREEN_BACK = 0x80000, 0x15738         # scratch screen; screen_back, the editor's (fill_rect draws there)
CLIP = 0x153b6                                 # clip_y_min, clip_y_max, clip_x_min, clip_x_max (words)
SCREEN_BYTES = 32000


@case("draw_grid_cell", count=200, max_insns=200_000)
def draw_grid_cell(rng, shift):
    """cells over the screen and past its edges, the window now and then narrower than the screen"""
    while True:
        x, y = rng.choice((rng.randrange(-8, 324), rng.randrange(69, 175, 5))), rng.choice((rng.randrange(-8, 204), 6))
        window = word(0) + word(199) + word(0) + word(319) if rng.random() < 0.6 else \
            word(rng.randrange(0, 100)) + word(rng.randrange(100, 200)) + word(rng.randrange(0, 160)) + word(rng.randrange(160, 320))
        yield [x, y, rng.randrange(16)], {SCREEN_BACK + shift: long(SCREEN), CLIP + shift: window,
                                          SCREEN: bytes(rng.randrange(256) for _ in range(SCREEN_BYTES))}
