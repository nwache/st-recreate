"""Case generators for batch 100: music_irq, the music's Timer A handler, run as an interrupt (catalog `irq`, batch
89's way: the oracle enters through an exception frame and the `rte` ends the run).

Batch 89's tick: the read pointer before, at or past the step's end (signed compares included). Past it, the music's
mode decides (MUSIC_ON: 0 over, 1 looping as start_music sets it, 2 once): the next step of a short sequence in the
buffer, or its 0 terminator -- back to the first step when looping, finished otherwise. Each step holds a sample
pointer, a length and a rate (the rates either side of set_timer_a_rate's slow threshold).
"""
from recreate_kit.batch.cases import case
from gen_batch89 import BUFFER, _tick
from world import long, word

MUSIC_ON, MUSIC_SEQUENCE, MUSIC_SEQ_PTR = 0x2baba, 0x2bab6, 0x255ac
STEPS = BUFFER + 0x400                            # the sequence, clear of the tick's sample bytes
STEP_BYTES = 10
RATES = (0x20, 0x96, 0xfe, 0x100, 0x7fff)


def _step(rng, last):
    if last:
        return long(0) + long(rng.randrange(1 << 32)) + word(rng.randrange(1 << 16))   # the terminator: only its pointer counts
    return long(BUFFER + rng.randrange(0x100)) + long(rng.choice((0, 1, 0x40, rng.randrange(1 << 16)))) + word(rng.choice(RATES))


# poison=False: the handler reads SAMPLE_READ_PTR and writes it back; inverted, it is a wild address (batch 89)
@case("music_irq", count=60, poison=False)
def music_irq(rng, shift):
    while True:
        pokes = _tick(rng, shift)
        steps = rng.randint(1, 4)
        table = b"".join(_step(rng, n == steps) for n in range(steps + 1))
        at = rng.randrange(steps + 1)              # the next step: one of the sequence's, or its terminator
        if rng.random() < 0.3:
            at = steps
        pokes.update({STEPS: table, MUSIC_SEQUENCE + shift: long(STEPS), MUSIC_SEQ_PTR + shift: long(STEPS + at * STEP_BYTES),
                      MUSIC_ON + shift: bytes([rng.choice((0, 1, 1, 2, rng.randrange(256)))])})
        yield [], pokes
