"""Case generators for batch 57: the MFP state the sample player saves, read through the kit's opt-in MFP
slots (project.toml `hw_mfp_registers`), each register's byte declared by the case."""
from recreate_kit.batch.cases import HW_SEED, case

MFP_REGISTERS = (0xfffa07, 0xfffa09, 0xfffa13, 0xfffa15, 0xfffa17, 0xfffa19, 0xfffa1f)   # IERA .. VR, TACR, TADR
MFP_SAVED = 0x255b0


@case("save_mfp_state", count=30)
def save_mfp_state(rng, shift):
    while True:
        yield [], {HW_SEED: {reg: rng.randrange(256) for reg in MFP_REGISTERS},
                   MFP_SAVED + shift: bytes(rng.randrange(256) for _ in range(7))}
