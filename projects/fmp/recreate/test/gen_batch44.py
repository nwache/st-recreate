"""Case generators for batch 44: the sample player's MFP and YM2149 glue.

They only store to the chips, so a case has nothing to set up but restore_mfp_state's saved bytes; the
differential compares the kit's hardware-write and PSG ledgers (the ordered stores) with the oracle's.
"""
from recreate_kit.batch.cases import HW_SEED, case

MFP_SAVED = 0x255b0                          # save_mfp_state's seven bytes, in TEXT


MFP_IERA, MFP_IMRA, MFP_VR = 0xfffa07, 0xfffa13, 0xfffa17


@case("enable_timer_a", count=20)
def enable_timer_a(rng, shift):
    """the three registers' bytes as the machine holds them: the read-modify-writes keep their other bits"""
    while True:
        yield [], {HW_SEED: {MFP_IMRA: rng.randrange(256), MFP_IERA: rng.randrange(256), MFP_VR: rng.randrange(256)}}


@case("ym_silence_all", count=3)
def ym_silence_all(rng, shift):
    while True:
        yield [], {}


@case("restore_mfp_state", count=20)
def restore_mfp_state(rng, shift):
    while True:
        yield [], {MFP_SAVED + shift: bytes(rng.randrange(256) for _ in range(7))}
