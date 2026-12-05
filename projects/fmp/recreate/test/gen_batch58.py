"""Case generators for batch 58: the sample player's two starts, on batch 57's seeded MFP registers.

Each saves the MFP state (the seven reads), sets Timer A's vector, rate and enables, silences the YM: the
differential compares the hardware-write and PSG ledgers and the TEXT bytes (pointers, saved registers).
"""
from recreate_kit.batch.cases import HW_SEED, case
from gen_batch57 import MFP_REGISTERS, MFP_SAVED
from world import long, word

SAMPLE_START, SAMPLE_RATE, SAMPLE_MODE = 0x2bb0e, 0x2bb18, 0x2bb1a   # end, start (8 bytes); rate; mode
MUSIC_SEQUENCE = 0x2bab6
STEPS = 0x56000                                     # a scratch step list: pointer, length, rate
RATES = (0x10, 0xfe, 0xff, 0x100, 0x7fff, 0x8000)   # either side of set_timer_a_rate's /16 switch, a negative word


def _mfp(rng, shift):
    return {HW_SEED: {reg: rng.randrange(256) for reg in MFP_REGISTERS},
            MFP_SAVED + shift: bytes(rng.randrange(256) for _ in range(7))}


def _rate(rng):
    return rng.choice(RATES + (rng.randrange(1 << 16),))


@case("start_sample_sv", count=40)
def start_sample_sv(rng, shift):
    """a sample anywhere, its rate either side of 0xff, the one-pass (mode 0) or the repeating handler"""
    while True:
        start = rng.randrange(1 << 24)
        mode = rng.choice((0, 0, 1, rng.randrange(1 << 16)))
        yield [], {**_mfp(rng, shift), SAMPLE_START + shift: long(start + rng.randrange(1 << 16)) + long(start),
                   SAMPLE_RATE + shift: word(_rate(rng)) + word(mode)}


@case("start_music_sv", count=40)
def start_music_sv(rng, shift):
    """the first step anywhere in a scratch list; its length wraps the 32-bit sum now and then"""
    while True:
        step = STEPS + 2 * rng.randrange(16)
        length = rng.choice((rng.randrange(1 << 16), rng.randrange(1 << 32)))
        yield [], {**_mfp(rng, shift), MUSIC_SEQUENCE + shift: long(step),
                   step: long(rng.randrange(1 << 32)) + long(length) + word(_rate(rng))}
