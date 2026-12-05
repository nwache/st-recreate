"""The repeating STORE (OS_SCHED_EVERY_STORE, FMP batch 97), behaviourally on both shores and through emu's encoder.

test_sched_model.py's probe pins a repeating store ending a wait at its first arrival; with one wait that is also what
a one-shot store does. Here one site is waited at TWICE, the watched byte put back between: a repeating store ends
both waits, a one-shot store leaves the second spinning. The oracle runs planted 68000 code through emu.run; the
candidate polls its own sched_poll8 at the same site. And emu.schedule_entries' `store` key is exercised as a caller
uses it, not read back from its source.

Skips whole when the shared oracle or a C compiler is absent, as test_write_ledger.py does.
"""
import ctypes
import struct

import pytest

from kit_smoke_project import bind

harness = bind()
emu = harness.emu

PLANT = 0x80000                       # the planted routine, clear of the smoke image's code and data
WATCH = 0x41000                       # the byte both waits watch
HELD, WANT = 0x19, 0x99               # what it holds while waiting, and the release
# move.b #HELD,WATCH ; bsr.s wait ; move.b #HELD,WATCH ; bsr.s wait ; rts
# wait: cmpi.b #WANT,WATCH ; bne.s wait ; rts
MOVE_B_IMM_ABS, CMPI_B_IMM_ABS, BSR_S, BNE_S, RTS = 0x13FC, 0x0C39, 0x6100, 0x6600, 0x4E75
WAIT_OFFSET = 22                      # the wait's cmpi: the site both waits arrive at
CODE = (struct.pack(">HHI", MOVE_B_IMM_ABS, HELD, WATCH) + struct.pack(">H", BSR_S | (WAIT_OFFSET - 10))
        + struct.pack(">HHI", MOVE_B_IMM_ABS, HELD, WATCH) + struct.pack(">H", BSR_S | (WAIT_OFFSET - 20))
        + struct.pack(">H", RTS)
        + struct.pack(">HHI", CMPI_B_IMM_ABS, WANT, WATCH) + struct.pack(">H", BNE_S | 0xF6) + struct.pack(">H", RTS))
SITE = PLANT + WAIT_OFFSET
SHORT_RUN = 10_000                    # a wait left spinning runs into this rather than the default cap


def _entry(**extra):
    return {"pc": SITE, "nth": 1, "addr": WATCH, "width": 1, "value": WANT, "every": True, **extra}


def test_the_encoder_gives_every_store_its_kind_and_refuses_store_alone():
    flat = emu.schedule_entries([_entry(store=True)])
    assert flat[emu.OS_SCHED_F_KIND] == emu.OS_SCHED_EVERY_STORE
    assert emu.schedule_entries([_entry(store=False)])[emu.OS_SCHED_F_KIND] == emu.OS_SCHED_EVERY
    with pytest.raises(ValueError, match="without `every`"):
        emu.schedule_entries([{"pc": SITE, "addr": WATCH, "width": 1, "value": WANT, "store": True}])
    with pytest.raises(ValueError, match="needs a `pc`"):
        emu.schedule_entries([{"insn": 5, "addr": WATCH, "width": 1, "value": WANT, "every": True, "store": True}])
    assert emu.schedule_entries([{"pc": SITE, "addr": WATCH, "width": 1, "value": WANT, "store": False}])


def test_the_oracle_ends_two_waits_at_one_site_with_one_repeating_store():
    image = bytearray(harness.make_image())
    image[PLANT:PLANT + len(CODE)] = CODE
    emu.run(image, PLANT, max_insns=SHORT_RUN, schedule=[_entry(store=True)], wait_sites=[SITE])
    assert (emu._LIB.osh_sched_arrivals(), emu._LIB.osh_sched_applied()) == (2, 1)


def test_a_one_shot_store_leaves_the_second_wait_spinning():
    """The control: what the repeating store is for (and what the case above would show if it fired once)."""
    image = bytearray(harness.make_image())
    image[PLANT:PLANT + len(CODE)] = CODE
    one_shot = {"pc": SITE, "nth": 1, "addr": WATCH, "width": 1, "value": WANT}
    with pytest.raises(RuntimeError, match="did not reach"):
        emu.run(image, PLANT, max_insns=SHORT_RUN, schedule=[one_shot], wait_sites=[SITE])


def test_the_candidate_ends_two_waits_at_one_site_with_one_repeating_store():
    lib = harness._lib
    harness._seed_candidate_sched(emu.schedule_entries([_entry(store=True)]), [SITE])
    image = (ctypes.c_uint8 * emu.loader.IMAGE_SIZE)()
    for _ in range(2):                            # each wait: the byte put back, then one poll ends it
        image[WATCH] = HELD
        assert lib.sched_poll8(image, WATCH, SITE) == WANT
    assert (lib.g_sched_site_polls(0), lib.g_sched_applied()) == (2, 1)
