"""Case generators for batch 124: main, the program's main, to the main menu.

main sets the machine up -- the text cursor, the key click (Supexec), the IKBD bit table, the screens, the IKBD
driver, Timer C, the mouse cursor, the font -- allocates the full-screen buffer, loads the frame sprites
(cadre.PAK, the game's own) and enters main_menu, which never returns. A case stops at main_menu's entry (its own
stop, cases.STOP), on batch 23's scene. Host only.
"""
from pathlib import Path

import harness
from recreate_kit.batch.cases import STOP, case
from gen_batch23 import _scene
from world import long

BIN = Path(__file__).resolve().parents[2] / "bin"
MAIN_MENU_PC = 0x1165a
TIMER_C_COUNT = 0x2ab44


@case("main", count=6, poison=False, max_insns=50_000_000)
def main(rng, shift):
    while not shift:
        _, pokes = _scene(rng, shift)
        staged, _ = harness.stage_files([("cadre.PAK", (BIN / "CADRE.PAK").read_bytes())])
        pokes.update(staged)
        pokes.update({TIMER_C_COUNT + shift: long(rng.randrange(1 << 32)), STOP: MAIN_MENU_PC + shift})
        yield [], pokes
