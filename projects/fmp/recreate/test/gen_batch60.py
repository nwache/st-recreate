"""Case generators for batch 60: the sound effects, each a play_sample call (wait_mode 1, cut) on a sonful.pak
entry, through Supexec on batch 57's seeded MFP registers.

No sample is playing, so play_sample starts at once: its waits are batch 59's (pinned there through the
scheduled-write model), and these stay splice-able. The entry pointers are random; the lengths are the original's
fourteen (a constant table in the native C since batch 133, which the game never writes, so GCC may fold an effect's
length from it), and what lies past them random (sfx_loop's / sfx_3_plus' n past 13 reads there). No poison pass: one
flipping SAMPLE_PLAYING would send the original into a wait no schedule ends.
"""
from recreate_kit.batch.cases import case
from gen_batch58 import _mfp
from world import long, word

SOUND_SAMPLES, SOUND_LENGTHS = 0x2b214, 0x2966c
SAMPLE_PLAYING, SAMPLE_CURRENT_ID = 0x2ab8a, 0x2bace
ENTRIES = 24                                      # past the 14 the effects use, for sfx_loop's / sfx_3_plus' n
SOUND_ENTRIES, ENTRY_BYTES = 14, 4                # sonful.pak's entries: the lengths the original's table holds
FIXED = ("sfx_00", "sfx_08", "sfx_07", "sfx_10", "sfx_02", "sfx_04", "sfx_04_b", "sfx_09", "sfx_09_b", "sfx_11",
         "sfx_01", "sfx_12", "sfx_12_b", "sfx_12_short", "sfx_12_short_b", "sfx_13")


def _state(rng, shift):
    return {**_mfp(rng, shift), SAMPLE_PLAYING + shift: word(0), SAMPLE_CURRENT_ID + shift: word(rng.randrange(1 << 16)),
            SOUND_SAMPLES + shift: b"".join(long(rng.randrange(1 << 24)) for _ in range(ENTRIES)),
            SOUND_LENGTHS + SOUND_ENTRIES * ENTRY_BYTES + shift:
                b"".join(long(rng.randrange(1 << 32)) for _ in range(ENTRIES - SOUND_ENTRIES))}


for _name in FIXED:
    case(_name, count=10, poison=False)(lambda rng, shift: (([], _state(rng, shift)) for _ in iter(int, 1)))


@case("sfx_loop", count=40, poison=False)
def sfx_loop(rng, shift):
    while True:
        yield [rng.randrange(ENTRIES)], _state(rng, shift)


@case("sfx_3_plus", count=40, poison=False)
def sfx_3_plus(rng, shift):
    """n from -3 (entry 0) up, the word sum included"""
    while True:
        yield [rng.randrange(-3, ENTRIES - 3)], _state(rng, shift)
