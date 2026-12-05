"""Case generators for batch 106: two pieces of register glue.

crt0_set_a4 loads a4 with the small-data base ($30E6E): each case enters with a4 holding something else (the catalog
puts its argument in a4), so the run's a4 out is the routine's own.

ikbd_send_byte waits for the IKBD ACIA's transmit register to be empty (TDRE, bit 1 of the status at $FFFC00, a byte
the case declares through the seeded hardware model) and writes d1's low byte to the data port $FFFC02, which the write
ledger compares. The status always has TDRE set: with it clear the original spins for ever on a byte that never
changes (the kit has no model of a status that does). Its other bits and d1's upper bytes are random.
"""
from recreate_kit.batch.cases import HW_SEED, case

ACIA_STATUS, TX_RDY = 0xfffc00, 0x02
SMALL_DATA_BASE = 0x30e6e


@case("crt0_set_a4", count=10)
def crt0_set_a4(rng, shift):
    while True:
        yield [rng.choice((0, 0xffffffff, SMALL_DATA_BASE + 2, rng.randrange(1 << 32)))], {}


@case("ikbd_send_byte", count=30)
def ikbd_send_byte(rng, shift):
    while True:
        status = rng.randrange(256) | TX_RDY
        yield [rng.choice((0x80, 0x01, 0x14, 0x0a, rng.randrange(1 << 32)))], {HW_SEED: {ACIA_STATUS: status}}
