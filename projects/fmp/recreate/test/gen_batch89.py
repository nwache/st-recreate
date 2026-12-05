"""Case generators for batch 89: the sample player's Timer A handlers, run as interrupts -- the oracle enters them
through an exception frame (catalog `irq`), so whichever `rte` they take ends the run.

A tick reads the next sample byte: before the end it goes out as three YM2149 register writes (compared through the
kit's PSG ledger; the movep mirrors at $ff8804 / $ff8806 are decoded as the select / data ports); past the end the
one-pass handler finishes (the idle handler on Timer A, the MFP put back, SAMPLE_PLAYING cleared) and the repeating
one counts a pass off (finishing at none, SAMPLE_LOOPING never), bends the rate when a pitch step is set, and
rewinds. The read pointer sits before, at or past the end, signed comparisons included.
"""
from recreate_kit.batch.cases import case
from gen_batch12 import _noise
from gen_batch23 import _scene
from gen_batch44 import MFP_SAVED
from world import long, word

SAMPLE_READ_PTR, SAMPLE_END_PTR = 0x255a8, 0x255a4    # longs in the TEXT
SAMPLE_START, SAMPLE_RATE, SAMPLE_REPEATS, SAMPLE_PITCH_STEP = 0x2bb12, 0x2bb18, 0x2bb1c, 0x2bb1e
SAMPLE_PLAYING = 0x2ab8a
BUFFER = 0xa0000
LOOPING = 0xff


def _tick(rng, shift):
    _, pokes = _scene(rng, shift)
    at = BUFFER + rng.randrange(0x100)
    end = at + rng.choice((-1, 0, 0, 1, 5, rng.randrange(-3, 3)))   # past, at or before the end
    if rng.random() < 0.1:                       # a "negative" end: the compare is signed
        end = 0x80000000 + rng.randrange(1 << 16)
    pokes.update({BUFFER: _noise(rng, 0x200), SAMPLE_READ_PTR + shift: long(at), SAMPLE_END_PTR + shift: long(end & 0xffffffff),
                  MFP_SAVED + shift: bytes(rng.randrange(256) for _ in range(7)),
                  SAMPLE_PLAYING + shift: word(rng.choice((1, 1, rng.randrange(1 << 16))))})
    return pokes


# poison=False: the handlers read SAMPLE_READ_PTR and write it back; inverted, it is a wild address
@case("sample_irq_once", count=40, poison=False)
def sample_irq_once(rng, shift):
    while True:
        yield [], _tick(rng, shift)


@case("sample_irq_repeat", count=60, poison=False)
def sample_irq_repeat(rng, shift):
    while True:
        pokes = _tick(rng, shift)
        pokes.update({SAMPLE_START + shift: long(BUFFER + rng.randrange(0x100)),
                      SAMPLE_RATE + shift: word(rng.choice((0x20, 0x96, 0xfe, rng.randrange(1 << 16)))),
                      SAMPLE_REPEATS + shift: word(rng.choice((LOOPING, LOOPING, 1, 1, 2, 5, 0, rng.randrange(1 << 16)))),
                      SAMPLE_PITCH_STEP + shift: word(rng.choice((0, 0, 3, 0xfffd, rng.randrange(1 << 16))))})
        yield [], pokes
