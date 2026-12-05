"""Case generators for batch 27: the overview's legend."""
from recreate_kit.batch.cases import case
from gen_batch23 import _scene
from world import word

VIEW_STATE_B, VIEW_STATE_D, VIEW_STATE_F = 0x2ae3a, 0x2ae3e, 0x2ae40
MINIMAP_LOW_WATER, MINIMAP_HIGH_WATER = 0x2b1d4, 0x2b1d6
ASTRONEFS_OWNED, OWNED_SLOTS = 0x2abfe, 0x2ad5a
PLAYER_NAMES, NAME_BYTES, NAME_MAX = 0x29104, 32, 16    # 32 bytes per player from player 0; the frame centres 0-16 cells


@case("draw_overview_legend", count=60, max_insns=4_000_000)
def draw_overview_legend(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        pokes[ASTRONEFS_OWNED + shift] = b"".join(word(rng.choice((0, 1, 2, 4))) for _ in range(5))
        pokes[OWNED_SLOTS + shift] = b"".join(word(rng.randrange(1, 5)) for _ in range(25))
        for address in (VIEW_STATE_B, VIEW_STATE_F):
            pokes[address + shift] = word(rng.choice((0, 0xffff, rng.randrange(0x10000))))
        for address in (VIEW_STATE_D, MINIMAP_LOW_WATER, MINIMAP_HIGH_WATER):
            pokes[address + shift] = word(rng.choice((0, 1)))
        yield [], pokes


@case("draw_overview_frame", count=40, max_insns=4_000_000)
def draw_overview_frame(rng, shift):
    while True:
        state, pokes = _scene(rng, shift)
        for pointer in (0x2b110, 0x2b1bc, 0x2b122):            # the frame pieces', ore icon's and digits' banks
            pokes[pointer + shift] = pokes[0x2b108 + shift]
        pokes[0x2abd8 + shift] = word(rng.randrange(1, 26))      # the turn number
        name = bytes(rng.choice(b"ABCDEFGHIJKLMNOPQRSTUVWXYZ") for _ in range(rng.randint(0, NAME_MAX)))
        pokes[PLAYER_NAMES + NAME_BYTES * state.current_player + shift] = name + b"\0"   # (the world's names are empty)
        yield [], pokes
