"""Case generators for batch 109: fdc_wait_done -- fdc_delay's settling loop (d7 out), then a poll of the MFP's GPIP
until bit 5, the FDC's interrupt line, is low.

GPIP is a byte the case declares through the seeded hardware model, a static one: with bit 5 high the original would
spin for ever (the kit has no model of a line that changes), so every case has it low -- the command done -- and the
poll ends at its first read. The other bits (the monitor type in bit 7, the ACIA's line in bit 4 ...) are random.
"""
from recreate_kit.batch.cases import HW_SEED, case

MFP_GPIP, FDC_IRQ = 0xfffa01, 0x20


@case("fdc_wait_done", count=10)
def fdc_wait_done(rng, shift):
    while True:
        yield [], {HW_SEED: {MFP_GPIP: rng.randrange(256) & ~FDC_IRQ}}
