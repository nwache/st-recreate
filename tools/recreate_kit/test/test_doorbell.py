"""The oracle's DOORBELL (shim.c, "THE DOORBELL"; emu.run's `doorbell`): a long store to the doorbell's address is a PC,
not a store. A spliced program's C polls its waits away from the original's instructions and rings the original
site's PC there first (FMP's atari/splice/sched_target.c), so a schedule keyed on the original's PCs reaches it.

The planted routine is that C's shape: ring SITE, read the watched byte, loop until it holds WANT. SITE is no
instruction of the routine's, so only the ring can make it an arrival. What could go quietly wrong: the ring
counted but also stored (a byte the original never writes, so every spliced case would differ there), counted
after the read instead of before it (one poll late), or a stop ring ignored (the run going on past the case's stop).

Skips whole when the shared oracle or a C compiler is absent, as test_write_ledger.py does.
"""
import struct

import pytest

from kit_smoke_project import bind

harness = bind()
emu = harness.emu

PLANT = 0x80000                       # the planted routine, clear of the smoke image's code and data
WATCH = 0x41000                       # the byte the wait watches
BELL = 0x41004                        # the doorbell
SITE = 0x12340                        # the original's wait site the ring names: no instruction here
HELD, WANT = 0x19, 0x99
# loop: move.l #SITE,BELL ; cmpi.b #WANT,WATCH ; bne.s loop ; rts
MOVE_L_IMM_ABS, CMPI_B_IMM_ABS, BNE_S, RTS = 0x23FC, 0x0C39, 0x6600, 0x4E75
MOVE_W_IMM_D0, DBF_D0, LOOP_TURNS = 0x303C, 0x51C8, 2000   # move.w #n,d0 ; loop: dbf d0,loop
LOOP_BYTES = 10 + 8 + 2
CODE = (struct.pack(">HII", MOVE_L_IMM_ABS, SITE, BELL) + struct.pack(">HHI", CMPI_B_IMM_ABS, WANT, WATCH)
        + struct.pack(">H", BNE_S | (-LOOP_BYTES & 0xFF)) + struct.pack(">H", RTS))
SHORT_RUN = 10_000                    # a wait left spinning runs into this


def _image():
    image = bytearray(harness.make_image())
    image[PLANT:PLANT + len(CODE)] = CODE
    image[WATCH] = HELD
    return image


def _release(nth):
    return [{"pc": SITE, "nth": nth, "addr": WATCH, "width": 1, "value": WANT}]


def test_a_ring_is_an_arrival_at_its_pc_and_stores_nothing():
    final, writes, _ = emu.run(_image(), PLANT, max_insns=SHORT_RUN, schedule=_release(3), wait_sites=[SITE], doorbell=BELL)
    assert emu._LIB.osh_sched_site_arrivals(0) == 3, "each ring is one arrival, and the third one's store ends the wait"
    assert final[BELL:BELL + 4] == bytes(4) and not any(BELL <= a < BELL + 4 for a in writes), "a ring is no store"


def test_the_store_lands_before_the_read_after_the_ring():
    """nth = 1: the first ring's store is what the first read sees, so the loop runs once"""
    emu.run(_image(), PLANT, max_insns=SHORT_RUN, schedule=_release(1), wait_sites=[SITE], doorbell=BELL)
    assert emu._LIB.osh_sched_site_arrivals(0) == 1


def test_without_the_doorbell_the_ring_is_a_plain_store_and_the_wait_spins():
    """The control: the same routine and schedule, no doorbell -- SITE is never arrived at"""
    with pytest.raises(RuntimeError):
        emu.run(_image(), PLANT, max_insns=SHORT_RUN, schedule=_release(1), wait_sites=[SITE])


def test_a_ring_of_the_stop_pc_ends_the_run_there():
    _, _, out = emu.run(_image(), PLANT, max_insns=SHORT_RUN, stop_pc=SITE, doorbell=BELL)
    assert out["final_pc"] == SITE and emu._LIB.osh_final_pc() == SITE


def test_a_ring_of_another_pc_does_not_stop_the_run():
    with pytest.raises(RuntimeError, match="did not reach"):
        emu.run(_image(), PLANT, max_insns=SHORT_RUN, stop_pc=SITE + 2, doorbell=BELL)


def test_the_doorbell_does_not_outlive_its_run():
    """emu.run installs it before every run: one left armed would swallow the next run's own stores there"""
    emu.run(_image(), PLANT, max_insns=SHORT_RUN, schedule=_release(1), wait_sites=[SITE], doorbell=BELL)
    image = _image()
    image[PLANT:PLANT + 12] = struct.pack(">HIIH", MOVE_L_IMM_ABS, SITE, BELL, RTS)    # move.l #SITE,BELL ; rts
    final, _, _ = emu.run(image, PLANT, max_insns=SHORT_RUN)
    assert final[BELL:BELL + 4] == struct.pack(">I", SITE)



def test_a_cap_past_2_to_the_32_is_kept():
    """osh_run's count is 64-bit: a cap of 2^32 + 1000 is not 1000. With a 32-bit count it wrapped, and this routine
    (2000 turns of a dbf loop, then rts) was cut short; a whole game turn on a spliced program passes 2^32"""
    image = _image()
    loop = struct.pack(">HH", MOVE_W_IMM_D0, LOOP_TURNS) + struct.pack(">HH", DBF_D0, -2 & 0xFFFF) + struct.pack(">H", RTS)
    image[PLANT:PLANT + len(loop)] = loop
    _, _, out = emu.run(image, PLANT, max_insns=(1 << 32) + 1000)
    assert out["ninsns"] > 1000
