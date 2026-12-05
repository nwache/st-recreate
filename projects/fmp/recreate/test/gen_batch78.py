"""Case generators for batch 78: computer_deploy's animated landing (batch 76 pinned only the plain deployment) and
computer_choose_landing, which draws a free site and deploys there animated.

The landing starts three samples in one run (the looping descent, then the touchdown and the step sound), which
the kit's write-through MFP model (project.toml's hw_mfp_write_through) now serves. Its waits are scheduled: the
touchdown's cut of the still-playing loop (play_sample's CUT_WAIT_PC), then computer_deploy's own two waits. Its
swaps are predicted exactly: the view scrolled from (0, 0) to where the last placed unit centres it (the C
center_view_on), a swap a step; the landing path, two frames a step; the board redrawn. Sites whose scroll would
take the run past OS_SCHED_MAX are left out. No press is down, so nothing cuts the animation short.

computer_choose_landing's xbios_random answers OS_RANDOM_VALUE every time, so a case picks a value whose mod 15 is a
site 1..14 no player took nor lies next to (the C landing_site_taken / nearby_site_taken): any other would loop.
"""
import ctypes
import struct
from pathlib import Path

import harness
from recreate_kit.batch.cases import case
from gen_batch16 import BANK
from gen_batch23 import _scene
from gen_batch33 import SHOT_SPRITES, VIEW_ROW
from gen_batch38 import _flip
from gen_batch39 import _board
from gen_batch60 import SAMPLE_PLAYING, _state as _sound
from gen_batch70 import SCHED_MAX
from gen_misc import LAST_KEY, MOUSE_BUTTONS
from world import G, long

BIN = Path(__file__).resolve().parents[2] / "bin"
SITES = sorted(int(path.stem[-2:]) for path in BIN.glob("DEPLOI*.DEP"))
TURRET, ASTRONEF = 4, 9
ANIMATED_UNITS = 4
LANDING_PATH_STEPS, FRAMES_PER_STEP = 23, 2       # DEPLOY_PATH_XS: the program's own path
CUT_WAIT_PC, DEPLOY_SAMPLE_WAIT_PC, DEPLOY_SOUND_WAIT_PC = 0x2495e, 0x1f654, 0x1f662
VIEW_COL = G["view_col"]
LANDING_SITE_COUNT = 15                           # LANDING_SITES: a site is drawn as a value mod this

_IMAGE = harness.candidate_image(harness.make_image({}))
for _name, _args in (("center_view_on", [ctypes.c_int16] * 2), ("landing_site_taken", [ctypes.c_int16]),
                     ("nearby_site_taken", [ctypes.c_int16])):
    getattr(harness._lib, _name).argtypes = [ctypes.POINTER(ctypes.c_uint8)] + _args
harness._lib.landing_site_taken.restype = harness._lib.nearby_site_taken.restype = ctypes.c_uint32


def _records(site):
    data = (BIN / f"DEPLOI{site:02d}.DEP").read_bytes()
    words = struct.unpack(f">{len(data) // 2}h", data)
    records, at = [], 0
    while words[at] != -1:
        records.append(words[at:at + 6])
        at += 6
    return records


def _scroll_steps(site):
    """the view's scroll from (0, 0): where the last of the four placed units (turrets, astronef) centres it"""
    animated = [r for r in _records(site) if r[0] in (TURRET, ASTRONEF)]
    _, col, row = animated[ANIMATED_UNITS - 1][:3]
    harness._lib.center_view_on(_IMAGE, col, row)
    view_row = int.from_bytes(bytes(_IMAGE[VIEW_ROW:VIEW_ROW + 2]), "big", signed=True)
    view_col = int.from_bytes(bytes(_IMAGE[VIEW_COL:VIEW_COL + 2]), "big", signed=True)
    return max(abs(view_col), abs(view_row))


def _store(shift, pc, nth):
    return {"pc": pc + shift, "nth": nth, "addr": SAMPLE_PLAYING + shift, "width": 2, "value": 0}


WAITS = 3


def _landing(rng, shift, site):
    """the board scene, the sound state, the site's file staged, the landing's swaps and sample waits scheduled"""
    _, pokes = _scene(rng, shift)
    _board(rng, shift, pokes)
    pokes.update(_sound(rng, shift))
    staged, _ = harness.stage_files([(f"deploi{site:02d}.dep", (BIN / f"DEPLOI{site:02d}.DEP").read_bytes())])
    pokes.update(staged)
    # the shot sprites' own bank (batch 33) sits at 0xC0000, where the harness stages files: the scene's shared bank
    pokes.update({MOUSE_BUTTONS + shift: b"\0", LAST_KEY + shift: b"\0", SHOT_SPRITES + shift: long(BANK)})
    waits = [_store(shift, pc, 1 + rng.choice((0, 1, 2))) for pc in (CUT_WAIT_PC, DEPLOY_SAMPLE_WAIT_PC, DEPLOY_SOUND_WAIT_PC)]
    swaps = _scroll_steps(site) + LANDING_PATH_STEPS * FRAMES_PER_STEP + 1
    _flip(rng, shift, pokes, swaps=swaps, schedule=waits)
    return pokes


AFFORDABLE = [site for site in SITES if _scroll_steps(site) + LANDING_PATH_STEPS * FRAMES_PER_STEP + 1 + WAITS <= SCHED_MAX]


def animated_case(rng, shift):
    """computer_deploy's animated landing on an affordable site, for a player in the game (gen_batch76 mixes these in)"""
    site = rng.choice(AFFORDABLE)
    pokes = _landing(rng, shift, site)
    players = int.from_bytes(pokes[G["num_players"] + shift], "big")   # a player in the game: its turrets are real units
    return [rng.randint(1, players), site, 1], pokes


@case("computer_choose_landing", count=8, poison=False, max_insns=600_000_000)
def computer_choose_landing(rng, shift):
    """a random value drawing an affordable site that is free (not taken, nor next to one taken). The host C judges the
    site on a scratch image at the Ghidra addresses, so the cases are drawn at shift 0 only (test_splice runs them there)"""
    while not shift:
        site = rng.choice(AFFORDABLE)
        pokes = _landing(rng, shift, site)
        scratch = harness.candidate_image(harness.make_image({k: v for k, v in pokes.items() if isinstance(k, int)}))
        if harness._lib.landing_site_taken(scratch, site) & 0xffff or harness._lib.nearby_site_taken(scratch, site) & 0xffff:
            continue
        pokes[harness.OS_RANDOM_VALUE] = (LANDING_SITE_COUNT * rng.randrange(1 << 20) + site).to_bytes(4, "big")
        yield [], pokes
