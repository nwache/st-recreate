"""Case generators for batch 110: timer_c_etv_shim, the Timer C handler the game installs to stand for TOS's own --
the routine in etv_timer ($400) called with _timr_ms ($442), then Timer C's in-service bit (MFP ISRB bit 5) cleared.
Run as an interrupt (catalog `irq`: the oracle enters through an exception frame, the `rte` ends the run).

The game never installs a routine in etv_timer (TOS's own is there), and the C can only call a routine whose C exists,
so the case puts set_mouse_hidden there -- a routine taking one word, its effect on the cursor state visible -- on
batch 9's cursor scene, and _timr_ms over the values set_mouse_hidden tells apart (0, 1, 0x100, -1) and 20 (TOS's
period). The ISRB clear is a read-modify-write of an unmodeled register: the write ledger holds its address, width
and store.
"""
from recreate_kit.batch.cases import case
from gen_batch9 import _cursor
from world import long, word

ETV_TIMER, TIMR_MS = 0x400, 0x442
SET_MOUSE_HIDDEN = 0x26c3c


@case("timer_c_etv_shim", count=20)
def timer_c_etv_shim(rng, shift):
    while True:
        pokes = _cursor(rng, shift)
        pokes.update({ETV_TIMER: long(SET_MOUSE_HIDDEN + shift), TIMR_MS: word(rng.choice((0, 1, 0x100, 0xffff, 20)))})
        yield [], pokes
