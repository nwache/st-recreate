"""Case generators for batch 99: play_intro_sequence, the intro -- the menu picture, the music loaded, maree3.son played,
pondeuse's title rising, then generic's sprite scrolling over the menu's lower band until a button or key.

The game's own files staged (musique.pak, maree3.son, pondeuse.pak, generic.pak: ~222 KB from $C0000). The music's
block takes the heap from heap_base ($58000) to ~$8C000 and the two .PAK blocks follow, so the full-screen buffer and
both screens sit above them ($A0000, $A8000, $B0000), below the file table ($BF000). No world scene: the intro reads
none of it, and batch 23's sprite bank ($90000) would lie in the heap. Batch 60's sound state (the MFP seeded).

The swaps run on batch 38's repeating tick, one arrival each. The sample is still playing when the title has risen:
its end is scheduled at the wait ($11A54) after a few polls, and the music's at unload_music's ($26090). The press
ends the scroll: a store into LAST_KEY or MOUSE_BUTTONS at the swap wait's arrival 1 + 148 (the title's frames) + m,
so the loop ends after its m-th frame; m from PRESS_FRAMES, some past one or two whole passes of 500, so the 2 s pause
and the restart run and show. Host only: its waits poll sites the splice moves.
"""
from pathlib import Path

import harness
from recreate_kit.batch.cases import case
from gen_batch12 import _noise
from gen_batch38 import SCREEN_BACK, SCREEN_FRONT, SWAP_VBL_WAIT_PC, _flip
from gen_batch60 import SAMPLE_PLAYING, _state as _sound
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import long

BIN = Path(__file__).resolve().parents[2] / "bin"
FILES = ("musique.PAK", "maree3.son", "pondeuse.PAK", "generic.PAK")   # as the program opens them (load_pak_resource adds .PAK)
PAK_SCREEN_BUFFER, BUFFER, BACK, FRONT = 0x2ab4c, 0xa0000, 0xa8000, 0xb0000
SCREEN_BYTES = 32000
MUSIC_STEPS, MUSIC_STEPS_BYTES = 0x29f46, 0x2a126 - 0x29f46     # up to the order table that follows it
SAMPLE_WAIT, UNLOAD_WAIT = 0x11a54, 0x26090        # the intro's wait for maree3.son, unload_music's for the music
TITLE_FRAMES = 300 - 0x99 + 1                     # y = 300 down to 153
PASS_FRAMES = 400 + 100                           # the loop's y = 400 down to -99, then the pause and round again
# the loop frames before the press, one per case: a few, a pass's edge, and well into a second and third pass, where
# the sprite (drawn at y / 2, clipped to rows 0x9a..0xc6) is visible -- its first frames each pass lie below the clip,
# so only a press some frames past a restart shows where the restart fell
PRESS_FRAMES = (1, 2, 7, 40, 150, PASS_FRAMES - 1, PASS_FRAMES, PASS_FRAMES + 3, PASS_FRAMES + 12, PASS_FRAMES + 60,
                2 * PASS_FRAMES + 12, 2 * PASS_FRAMES + 120)


@case("play_intro_sequence", count=12, poison=False, max_insns=2_000_000_000)
def play_intro_sequence(rng, shift):
    """the press after a few loop frames, or after one or two whole passes; a key or a button"""
    files, _ = harness.stage_files([(name, (BIN / name.upper()).read_bytes()) for name in FILES])
    for n in range(1 << 30):
        if shift:
            return
        pokes = dict(files)
        pokes.update(_sound(rng, shift))
        frames = PRESS_FRAMES[n % len(PRESS_FRAMES)]
        press = {"pc": SWAP_VBL_WAIT_PC + shift, "nth": 1 + TITLE_FRAMES + frames, "width": 1, "value": rng.choice((1, 2, 0x39)),
                 "addr": (LAST_KEY if n % 2 else MOUSE_BUTTONS) + shift}
        sample_end = {"pc": SAMPLE_WAIT + shift, "nth": rng.randint(1, 4), "addr": SAMPLE_PLAYING + shift, "width": 2, "value": 0}
        music_end = {"pc": UNLOAD_WAIT + shift, "nth": rng.randint(1, 4), "addr": SAMPLE_PLAYING + shift, "width": 2, "value": 0}
        _flip(rng, shift, pokes, ticking=True, schedule=[press, sample_end, music_end])
        pokes.update({PAK_SCREEN_BUFFER + shift: long(BUFFER), BUFFER: _noise(rng, SCREEN_BYTES), SCREEN_BACK + shift: long(BACK),
                      BACK: _noise(rng, SCREEN_BYTES), SCREEN_FRONT + shift: long(FRONT), FRONT: _noise(rng, SCREEN_BYTES),
                      MUSIC_STEPS + shift: b"\xa5" * MUSIC_STEPS_BYTES, LAST_KEY + shift: b"\0", MOUSE_BUTTONS + shift: b"\0"})
        pokes.pop(0xd8000, None)                  # _flip's own front screen: inside the staged files here
        yield [], pokes
