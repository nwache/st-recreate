"""Case generators for batch 47: AmigaDOS Open, the text cursor, the etv_timer shim's vector."""
from recreate_kit.batch.cases import case
from gen_batch13 import _staged
from gen_batch45 import TIMER_C_VECTOR
from world import long

SAVED_TIMER_C_ETV = 0x2a156
MODE_OLDFILE, MODE_NEWFILE = 1005, 1006


@case("dos_open", count=40)
def dos_open(rng, shift):
    """a staged file opened (MODE_OLDFILE) or created (MODE_NEWFILE), or a mode Open does not know"""
    while True:
        pokes, _, names = _staged(rng, opened=False)
        mode = rng.choice((MODE_OLDFILE, MODE_OLDFILE, MODE_NEWFILE, MODE_NEWFILE, 1004, 0, 0x100003ed))
        yield [rng.choice(names), mode], pokes


@case("hide_text_cursor", count=3)
def hide_text_cursor(rng, shift):
    while True:
        yield [], {}


@case("install_timer_c_etv_sv", count=10)
def install_timer_c_etv_sv(rng, shift):
    while True:
        yield [], {TIMER_C_VECTOR: long(rng.randrange(1 << 24)), SAVED_TIMER_C_ETV + shift: long(rng.randrange(1 << 32))}


@case("remove_timer_c_etv_sv", count=10)
def remove_timer_c_etv_sv(rng, shift):
    while True:
        yield [], {TIMER_C_VECTOR: long(rng.randrange(1 << 24)), SAVED_TIMER_C_ETV + shift: long(rng.randrange(1 << 24))}
