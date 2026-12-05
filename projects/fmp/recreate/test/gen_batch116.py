"""Case generators for batch 116: run_emblemes, the main menu's emblem editor run as a child program.

set_trap6_vector parks the keyboard flag in the TRAP #6 vector (batch 105's scene), then Pexec(0, "emblemes.tos", "",
"") runs EMBLEMES.TOS. The kit refuses Pexec but serves a DECLARED one in mode 0 (load and go: os.h,
os_declared_frame_ok): both sides log the call and its seven frame words and return the declared d0, the child's exit
code -- 0, a small code, or a GEMDOS error (file not found, not enough memory, ...). What is verified is the frame (the
mode, the three pointers in order), the Setexc before it, and the d0 passed back. The child itself is not run.
"""
from recreate_kit.batch.cases import DECLARED_CALL, case
from gen_batch23 import _scene
from gen_batch105 import KEYBOARD_REMAP, TRAP6_SLOT
from world import long

GEMDOS, PEXEC, PEXEC_WORDS = 1, 0x4b, 7               # mode, name.l, cmdline.l, env.l
EXIT_CODES = (0, 0, 1, 2, -1, -33, -39, -66, 0x7fffffff, -0x80000000)   # -33 EFILNF, -39 ENSMEM, -66 EPLFMT


@case("run_emblemes", count=20)
def run_emblemes(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        pokes.update({TRAP6_SLOT: long(rng.randrange(1 << 32)), KEYBOARD_REMAP + shift: bytes([rng.choice((0, 1, rng.randrange(256)))]),
                      DECLARED_CALL: {"trap": GEMDOS, "function": PEXEC, "words": PEXEC_WORDS,
                                      "result": rng.choice(EXIT_CODES + (rng.randrange(-(1 << 31), 1 << 31),))}})
        yield [], pokes
