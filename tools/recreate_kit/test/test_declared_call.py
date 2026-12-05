"""DECLARED CALLS (os.h): the one opt-in call with no model, its result a case's declared input (FMP batch 102).

A planted GEMDOS Fattrib on the oracle's side, test/kit_candidate.c's g_declared_fattrib on the candidate's: with the
call declared both return its result and log the call and its four argument words, so a binding that swaps two words
differs only in the event ledger -- which is what the differential has to catch. Then the guards: an undeclared call
still raises, a declaration the run never uses is refused, a declared MODELED call stays on its model, and the
encoder refuses a malformed declaration or one of the calls refused on purpose (Pterm0, Cauxin, Kbshift). The
XBIOS and BIOS doors are planted too, and the candidate's clearing between cases, and results at every width. Pexec is
declarable in mode 0 (load and go) only, on both sides (FMP batch 116).

Skips whole when the shared oracle or a C compiler is absent, as test_write_ledger.py does.
"""
import ctypes
import struct

import pytest

from kit_smoke_project import bind

harness = bind()
emu = harness.emu

PLANT = 0x80000
NAME, WFLAG, ATTRIB, FATTRIB, MALLOC = 0x41000, 1, 0x21, 0x43, 0x48
RESULT = 0x21
MOVE_W_IMM_SP, MOVE_L_IMM_SP, TRAP_1, LEA_SP, RTS = 0x3F3C, 0x2F3C, 0x4E41, 0x4FEF, 0x4E75
# move.w #ATTRIB,-(sp); move.w #WFLAG,-(sp); move.l #NAME,-(sp); move.w #$43,-(sp); trap #1; lea 10(sp),sp; rts
FATTRIB_CODE = (struct.pack(">HH", MOVE_W_IMM_SP, ATTRIB) + struct.pack(">HH", MOVE_W_IMM_SP, WFLAG)
                + struct.pack(">HI", MOVE_L_IMM_SP, NAME) + struct.pack(">HH", MOVE_W_IMM_SP, FATTRIB)
                + struct.pack(">HHHH", TRAP_1, LEA_SP, 10, RTS))
# move.l #16,-(sp); move.w #$48,-(sp); trap #1; addq.w #6,sp (lea 6(sp),sp); rts -- Malloc, which the model serves
MALLOC_CODE = (struct.pack(">HI", MOVE_L_IMM_SP, 16) + struct.pack(">HH", MOVE_W_IMM_SP, MALLOC)
               + struct.pack(">HHHH", TRAP_1, LEA_SP, 6, RTS))
DECLARED = {"trap": 1, "function": FATTRIB, "words": 4, "result": RESULT}
# Fopen(NAME, 0) on a name nothing staged: a MODELED call the model refuses
FOPEN = 0x3d
FOPEN_CODE = (struct.pack(">HH", MOVE_W_IMM_SP, 0) + struct.pack(">HI", MOVE_L_IMM_SP, NAME) + struct.pack(">HH", MOVE_W_IMM_SP, FOPEN)
              + struct.pack(">HHHH", TRAP_1, LEA_SP, 8, RTS))
TRAP_13, TRAP_14 = 0x4E4D, 0x4E4E
FLOPRD, DRVMAP = 8, 0x0a                         # an XBIOS and a BIOS function with no model
# nine words for Floprd (buf.l, filler.l, dev, sector, track, side, count), function 8, trap #14
FLOPRD_WORDS = (0x0004, 0x2000, 0x0000, 0x0000, 0, 1, 2, 0, 1)
FLOPRD_CODE = (b"".join(struct.pack(">HH", MOVE_W_IMM_SP, w) for w in reversed(FLOPRD_WORDS)) + struct.pack(">HH", MOVE_W_IMM_SP, FLOPRD)
               + struct.pack(">HHHH", TRAP_14, LEA_SP, 20, RTS))
DRVMAP_CODE = struct.pack(">HH", MOVE_W_IMM_SP, DRVMAP) + struct.pack(">HHHH", TRAP_13, LEA_SP, 2, RTS)
PEXEC, CMDLINE, ENV, PEXEC_LOAD_GO, PEXEC_LOAD = 0x4b, 0x41020, 0x41021, 0, 3
PEXEC_RESULT = 0                                 # the child's exit code


def _pexec_code(mode):
    """Pexec(mode, NAME, CMDLINE, ENV) as kit_candidate.c's g_declared_pexec frames it: 7 words, then the function"""
    return (b"".join(struct.pack(">HI", MOVE_L_IMM_SP, value) for value in (ENV, CMDLINE, NAME))
            + struct.pack(">HH", MOVE_W_IMM_SP, mode) + struct.pack(">HH", MOVE_W_IMM_SP, PEXEC)
            + struct.pack(">HHHH", TRAP_1, LEA_SP, 16, RTS))


PEXEC_DECLARED = {"trap": 1, "function": PEXEC, "words": 7, "result": PEXEC_RESULT}


def _image(code):
    image = bytearray(harness.make_image())
    image[PLANT:PLANT + len(code)] = code
    return image


def _differential(glue, declared=DECLARED, poison=False):
    return harness.differential(PLANT, {"_pokes": {PLANT: FATTRIB_CODE}}, glue, declared_call=declared, poison=poison)


@pytest.mark.parametrize("poison", [False, True])         # the poison pass's second candidate run is armed with it too
@pytest.mark.parametrize("result", [RESULT, -33, 0x12345678, 0x80000000])   # a byte, an error code, a long, the top bit
def test_a_declared_call_returns_its_result_and_logs_its_words_on_both_sides(poison, result):
    harness._lib.g_declared_fattrib.restype = ctypes.c_int32
    diffs, info = _differential(lambda lib, buf: lib.g_declared_fattrib(buf), poison=poison, declared={**DECLARED, "result": result})
    assert diffs == []
    assert info["regs"]["d0"] == result & 0xffffffff and info["ret"] & 0xffffffff == result & 0xffffffff
    _, _, out = emu.run(_image(FATTRIB_CODE), PLANT, declared_call=DECLARED)
    assert out["declared_served"] == 1


def test_a_binding_that_swaps_two_words_is_caught_by_the_event_ledger():
    with pytest.raises(AssertionError, match="event streams differ"):
        _differential(lambda lib, buf: lib.g_declared_fattrib_swapped(buf))


def test_an_undeclared_call_is_still_refused():
    with pytest.raises(RuntimeError, match="unmodeled"):
        emu.run(_image(FATTRIB_CODE), PLANT)


def test_a_declaration_the_run_never_uses_is_refused():
    with pytest.raises(AssertionError, match="never made"):
        harness.differential(PLANT, {"_pokes": {PLANT: struct.pack(">H", RTS)}}, lambda lib, buf: 0, declared_call=DECLARED)


def test_a_declared_modeled_call_stays_on_its_model():
    """Malloc declared with a result of 0x5555: the model serves it (its arena's first block) and the declaration is not
    used"""
    _, _, out = emu.run(_image(MALLOC_CODE), PLANT, declared_call={"trap": 1, "function": MALLOC, "words": 2, "result": 0x5555})
    assert out["d0"] == emu.OS_HEAP_BASE and out["declared_served"] == 0


def test_a_modeled_call_that_refuses_stays_refused_when_declared():
    """Fopen on a name nothing staged: the model refuses it, and a declaration must not turn that into a success"""
    with pytest.raises(RuntimeError, match="unmodeled"):
        emu.run(_image(FOPEN_CODE), PLANT, declared_call={"trap": 1, "function": FOPEN, "words": 3, "result": 6})


@pytest.mark.parametrize("code, declared", [(FLOPRD_CODE, {"trap": 14, "function": FLOPRD, "words": 9, "result": -1}),
                                            (DRVMAP_CODE, {"trap": 13, "function": DRVMAP, "words": 0, "result": 3})])
def test_the_xbios_and_bios_doors_serve_a_declared_call(code, declared):
    _, _, out = emu.run(_image(code), PLANT, declared_call=declared)
    assert out["declared_served"] == 1 and out["d0"] == declared["result"] & 0xffffffff


def test_the_candidate_forgets_a_declaration_at_the_next_arm():
    """arm_candidate with no declaration clears the last one: the same call is then refused on the candidate's side"""
    _differential(lambda lib, buf: lib.g_declared_fattrib(buf))
    harness.arm_candidate()
    harness._lib.g_declared_fattrib(harness.candidate_image(harness.make_image()))
    assert harness._lib.g_os_refusal_count() == 1, "a declaration from the previous case served this one"


def test_a_declared_pexec_in_load_and_go_mode_is_served_on_both_sides():
    """the child's exit code back and the seven frame words logged, the differential clean"""
    harness._lib.g_declared_pexec.restype = ctypes.c_int32
    diffs, info = harness.differential(PLANT, {"_pokes": {PLANT: _pexec_code(PEXEC_LOAD_GO)}},
                                       lambda lib, buf: lib.g_declared_pexec(buf, PEXEC_LOAD_GO), declared_call=PEXEC_DECLARED)
    assert diffs == [] and info["regs"]["d0"] == PEXEC_RESULT


def test_a_declared_pexec_in_any_other_mode_is_refused_on_both_sides():
    """mode 3 (load, no go) leaves the parent a basepage the model never built: refused although declared"""
    with pytest.raises(RuntimeError, match="unmodeled"):
        emu.run(_image(_pexec_code(PEXEC_LOAD)), PLANT, declared_call=PEXEC_DECLARED)
    harness.arm_candidate(declared_call=PEXEC_DECLARED)
    harness._lib.g_declared_pexec(harness.candidate_image(harness.make_image()), PEXEC_LOAD)
    assert harness._lib.g_os_refusal_count() == 1


def test_a_pexec_declaration_must_log_its_mode_word():
    with pytest.raises(ValueError, match="mode word"):
        emu.declared_call_args({**PEXEC_DECLARED, "words": 0})


@pytest.mark.parametrize("trap, function", [(1, 0x00), (1, 0x03), (13, 0x0b)])
def test_the_calls_refused_on_purpose_cannot_be_declared(trap, function):
    with pytest.raises(ValueError, match="refused on purpose"):
        emu.declared_call_args({"trap": trap, "function": function, "words": 0, "result": 0})


@pytest.mark.parametrize("bad, message", [({"trap": 2, "function": 1, "words": 0, "result": 0}, "trap"),
                                          ({"trap": 1, "function": 1 << 16, "words": 0, "result": 0}, "function"),
                                          ({"trap": 14, "function": 8, "words": 17, "result": 0}, "words"),
                                          ({"trap": 14, "function": 8, "words": 1, "result": 1 << 32}, "result"),
                                          ({"trap": 14, "function": 8, "result": 0}, "names no"),
                                          ({"trap": 1, "function": 1, "words": 0, "result": 0, "extra": 0}, "unknown key")])
def test_the_encoder_refuses_a_malformed_declaration(bad, message):
    with pytest.raises(ValueError, match=message):
        emu.declared_call_args(bad)
