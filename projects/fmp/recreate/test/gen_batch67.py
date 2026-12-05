"""Case generators for batch 67: handle_layer_click, a click while a layer is selected -- batch 66's
transporter_click cases with a layer's panel (its one slot by buttons 0-3: ore, or a tank, pontoon or crab from the
reserve) and the reserve's flags.

As batch 66, the drag button is left out (drag_unit_panel's waits sit at moved sites: that call stays unpinned).
"""
from recreate_kit.batch.cases import case
from gen_batch66 import transporter_click
from world import ORE_FIRST, UNITS, word

LAYER = 7
LAYER_PANEL_IDS = (0, 1, 2, 3, 8, 4)               # ore, tank, pontoon, crab, close, and one not handled
RESERVE_HAS = (0x2b11c, 0x2b11e, 0x2b120)          # tank, pontoon, crab


def _cargos(rng):
    return ([0, 0, 0, 0], [ORE_FIRST, 0, 0, 0], [rng.randrange(ORE_FIRST, 0x100), 0, 0, 0], [rng.randrange(1, UNITS), 0, 0, 0])


def _reserve(rng, shift, pokes):
    for flag in RESERVE_HAS:
        pokes[flag + shift] = word(rng.choice((0, 1, 1, 0x100)))


@case("handle_layer_click", count=600, poison=False, max_insns=20_000_000)
def handle_layer_click(rng, shift):
    yield from transporter_click(rng, shift, LAYER, LAYER_PANEL_IDS, _cargos, _reserve)
