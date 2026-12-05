"""Case generators for batch 49: more register glue (catalog `regs`) -- gprintf's digit helpers, Timer A's rate
and vector."""
from recreate_kit.batch.cases import case

OUT, CHAR = 0x50000, 0x50010
POWERS = (1, 10, 100, 1000, 10000, 100000)


@case("emit_decimal_digit", count=200)
def emit_decimal_digit(rng, shift):
    """a digit from each power, its quotient 0-9 mostly and now and then past 9 (the byte wraps past 255)"""
    while True:
        power = rng.choice(POWERS + (rng.randrange(1, 1 << 16),))
        quotient = rng.choice((rng.randrange(10), rng.randrange(10), 9, 10, rng.randrange(10, 300)))
        yield [quotient * power + rng.randrange(power), power, OUT], {OUT: bytes([rng.randrange(256)])}


@case("parse_hex_digit", count=100)
def parse_hex_digit(rng, shift):
    """digits, ':' (10), letters, and any other byte"""
    while True:
        char = rng.choice((rng.choice(b"0123456789:ABCDEFabcdef"), rng.randrange(256)))
        yield [CHAR], {CHAR: bytes([char])}


@case("set_timer_a_rate", count=40)
def set_timer_a_rate(rng, shift):
    """rates either side of 0xff, negative words, junk in d0's high word"""
    while True:
        rate = rng.choice((rng.randrange(0, 0xff), 0xfe, 0xff, 0x100, rng.randrange(0x100, 0x8000), rng.randrange(0x8000, 0x10000)))
        yield [rng.choice((0, rng.randrange(1 << 16))) << 16 | rate], {}


@case("set_timer_a_vector", count=10)
def set_timer_a_vector(rng, shift):
    while True:
        yield [rng.randrange(1 << 24)], {}
