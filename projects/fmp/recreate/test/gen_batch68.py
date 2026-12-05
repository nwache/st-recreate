"""Case generators for batch 68: handle_barge_click, a click while a barge is selected -- batch 66's
transporter_click cases with a barge's panel (four slots by buttons 0-3) and the seventh, `locked` word (0 from the
turn loop's dispatch; nonzero, no board clicks and a slot click loads the slot's item into the carried unit).

Units 5 and 6 are made a crab and a layer, so cargo holding them (twice: two slots) reaches the take-out's
cargo_slot_of path. The selected unit is always a barge, as the dispatch only calls this for one: an astronef
there would take ore with sfx_01, and the sfx_04_b after would wait for it (no IRQ ends it). As batch 66, the drag button is left out (unpinned).
"""
from recreate_kit.batch.cases import case
from gen_batch62 import _set
from gen_batch42 import RECTS
from gen_batch66 import REFS, transporter_click
from world import CARGO, CRAB, LAYER, ORE_FIRST, TYPE, UNITS, word

BARGE = 6
BARGE_PANEL_IDS = (0, 1, 2, 3, 8, 4)
CARGO_CRAB, CARGO_LAYER = 5, 6                    # unit numbers made a crab and a layer for every case


def _cargos(rng):
    return ([0, 0, 0, 0], [rng.randrange(1, UNITS), 0, 0, 0], [CARGO_CRAB, CARGO_CRAB, 0, 0], [3, CARGO_LAYER, CARGO_LAYER, 0],
            [ORE_FIRST, rng.randrange(ORE_FIRST, 0x100), 0, 0], [3, 4, 7, 8], [0, rng.randrange(1, UNITS), 0, 0])


def _kinds(rng, shift, pokes):
    _set(pokes, CARGO_CRAB, TYPE, [CRAB])
    _set(pokes, CARGO_LAYER, TYPE, [LAYER])


DRAWN_CASES = 1500
# the pinned cases (STATUS, "Mutation rerun, 2026-12-04"), after the drawn ones (which hash the same): a locked click
# on a slot holding ore ORE_FIRST with a unit in hand (the slot's ore loaded into it), and ORE_FIRST itself in hand
PINS = ("locked_ore_first", "carry_ore_first")
PIN_CASES = 6
PIN_TRIES = 400                                       # drawn cases tried per pinned kind
RECT_BYTES = 10


def _drawn(rng, shift):
    for args, pokes in transporter_click(rng, shift, BARGE, BARGE_PANEL_IDS, _cargos, _kinds, typed_share=1):
        yield args + [rng.choice((0, 0, 1, 0x100))], pokes


def _slot_point(pokes, slot):
    table = pokes[RECTS]
    for at in range(0, len(table) - 2, RECT_BYTES):
        rid, left, _, top, _ = (int.from_bytes(table[at + 2 * k:at + 2 * k + 2], "big") for k in range(5))
        if rid == slot:
            return left + 3, top + 2
    return None


def _pin(rng, kind, args, pokes):
    """a drawn case made pinned case `kind` (a cargo slot clicked), or None"""
    slot = rng.randrange(4)
    point = _slot_point(pokes, slot)
    if not point:
        return None
    refs = bytearray(pokes[REFS])
    unit = int.from_bytes(refs[0:2], "big")
    if kind == "locked_ore_first":
        carried = rng.randrange(1, UNITS)
        if carried == unit:
            return None
        cargo = [0, 0, 0, 0]
        cargo[slot] = ORE_FIRST
        _set(pokes, unit, CARGO, cargo)
        locked = 1
    else:
        carried, locked = ORE_FIRST, 0
    refs[2:4] = word(carried)
    pokes[REFS] = bytes(refs)
    return args[:4] + list(point) + [locked], pokes


@case("handle_barge_click", count=DRAWN_CASES + PIN_CASES * len(PINS), poison=False, max_insns=20_000_000, shards=2)
def handle_barge_click(rng, shift):
    """the drawn cases, then PIN_CASES of each pinned kind (made from further drawn cases)"""
    stream = _drawn(rng, shift)
    for _ in range(DRAWN_CASES):
        yield next(stream)
    for kind in PINS:
        made = 0
        for _ in range(PIN_TRIES):                    # bounded: a kind the scenes cannot stage yields fewer cases
            if made == PIN_CASES:
                break
            pinned = _pin(rng, kind, *next(stream))
            if pinned:
                made += 1
                yield pinned
