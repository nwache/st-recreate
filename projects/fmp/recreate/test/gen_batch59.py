"""Case generators for batch 59: play_sample and start_music, each starting through Supexec (the oracle runs the
supervisor routine nested, the C calls batch 58's C) on batch 57's seeded MFP registers.

A sample already playing (SAMPLE_PLAYING, which the Timer A interrupt clears) makes play_sample wait at one of
three sites, by its wait_mode; the generator predicts which, and the schedule clears the word there after a few
polls (cases.SCHEDULE). All three sites are declared on every case, so a wait at the wrong one is refused.
"""
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch58 import RATES, STEPS, _mfp
from world import long, word

SAMPLE_PLAYING, SAMPLE_CURRENT_ID = 0x2ab8a, 0x2bace
MUSIC_ON = 0x2baba
WAIT_FOR_END_PC, CUT_WAIT_PC, RESTART_CUT_WAIT_PC = 0x24948, 0x2495e, 0x249aa
WAIT_MODES = (0, 1, 2, 3, 4, -1, 0x7fff)              # the four, then past them and a negative (straight to the start)


def _signed(rng):
    return rng.randrange(-0x8000, 0x8000)


def _wait_site(wait_mode, playing, same_id):
    """where play_sample busy-waits, or None"""
    if wait_mode == 0:
        return WAIT_FOR_END_PC                        # its first read is already the loop's
    if playing and wait_mode == 1:
        return CUT_WAIT_PC
    if playing and wait_mode == 3 and not same_id:
        return RESTART_CUT_WAIT_PC
    return None


@case("play_sample", count=200, poison=False)
def play_sample(rng, shift):
    """every wait mode with a sample playing or not, the same id or another, the IRQ ending it after 1-4 polls"""
    while True:
        wait_mode = rng.choice(WAIT_MODES)
        playing = rng.choice((0, 1, rng.randrange(1 << 16)))
        sfx_id = rng.choice((0, 1, 9, _signed(rng)))
        same_id = rng.random() < 0.5
        current = sfx_id if same_id else (sfx_id + rng.randrange(1, 1 << 16)) & 0xffff
        pokes = {**_mfp(rng, shift), SAMPLE_PLAYING + shift: word(playing), SAMPLE_CURRENT_ID + shift: word(current),
                 WAIT_SITES: [pc + shift for pc in (WAIT_FOR_END_PC, CUT_WAIT_PC, RESTART_CUT_WAIT_PC)], SCHEDULE: []}
        site = _wait_site(wait_mode, playing, same_id)
        if site is not None and playing:
            pokes[SCHEDULE] = [{"pc": site + shift, "nth": rng.randrange(1, 5), "addr": SAMPLE_PLAYING + shift, "width": 2,
                                "value": 0}]
        args = [rng.randrange(1 << 24), rng.choice((0, rng.randrange(1 << 16), rng.randrange(1 << 32))),
                rng.choice(RATES[:-1] + (-1, _signed(rng))), rng.choice((0, 1, _signed(rng))), rng.choice((0, 1, 0xff, _signed(rng))),
                wait_mode, rng.choice((0, -20, 20, _signed(rng))), sfx_id]
        yield args, pokes


@case("start_music", count=40)
def start_music(rng, shift):
    while True:
        step = STEPS + 2 * rng.randrange(16)
        yield [step], {**_mfp(rng, shift), MUSIC_ON + shift: bytes([rng.randrange(256)]),
                       step: long(rng.randrange(1 << 32)) + long(rng.randrange(1 << 32)) + word(rng.choice(RATES))}
