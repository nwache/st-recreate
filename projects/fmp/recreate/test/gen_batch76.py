"""Case generators for batch 76: computer_deploy, a computer player's units placed from the game's own deploiNN.dep
(staged as the program spells it, NN the landing site), on batch 7's worlds.

Cases do not animate: the animated landing starts two samples in one run (sfx_12, then sfx_12_short after the first
is stopped), and the second start reads back MFP registers the first wrote, which the seeded hardware model refuses
(it drops hardware writes). That path, and its two sample waits, stay unpinned.
"""
from pathlib import Path

import harness
from recreate_kit.batch.cases import case
from gen_batch78 import animated_case
from world import world

BIN = Path(__file__).resolve().parents[2] / "bin"
SITES = sorted(int(path.stem[-2:]) for path in BIN.glob("DEPLOI*.DEP"))


@case("computer_deploy", count=60, poison=False, max_insns=600_000_000)
def computer_deploy(rng, shift):
    """every site's file, for any player"""
    while True:
        _, pokes = world(rng, shift)
        site = rng.choice(SITES)
        staged, _ = harness.stage_files([(f"deploi{site:02d}.dep", (BIN / f"DEPLOI{site:02d}.DEP").read_bytes())])
        pokes.update(staged)
        if not shift and rng.random() < 0.2:          # batch 78: the animated landing, host only (its waits sit at
                                                      # sites the splice moves)
            yield animated_case(rng, shift)
            continue
        yield [rng.randint(1, 4), site, 0], pokes
