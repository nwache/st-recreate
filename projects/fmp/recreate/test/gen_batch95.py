"""Case generators for batch 95: ai_layer_fetch_and_build, a weather layer's errand -- to the ore, load it, build a
crab or a tank from it.

Batch 92's scene. The current player's command list holds the errand {AI_ORE_RUN, layer, ore col, ore row, loaded}
for a layer of its own, with ore on a hex whose neighbours its route reaches (batch 92's _costs) -- or, now and then,
no errand at all, so ai_plan_ore_run plans one (or finds none). Some errands are already loaded; some are dropped on
sight (the layer another player's or stuck, the ore gone, or its hex in another player's zone or behind
ORE_BLOCKING_FLAGS). Each step is animated with its sound: batch 92's _settle schedules the waits' clears.

The reserve always has the unit build_type asks for. Once the ore is aboard and points remain, the original builds
it. With none to build, it calls ai_command_done, which drops the list's first entry but spends no points, and goes
round again for ever. The game's own errands never reach that state (it plans a build only when the reserve has one).
"""
from recreate_kit.batch.cases import case
from gen_batch7 import neighbours_of
from gen_batch62 import _set
from gen_batch91 import _on_board, _record
from gen_batch92 import _costs, _scene, _settle
from world import BOARD_ROWS, CRAB, FLAGS, G, HEX_FLAGS, HEXES, LAYER, ORE_FIRST, OWNER, ROW, COL, STUCK, TANK, UNIT_MAP, word

AI_ORE_RUN = 2
UNREACHED = 32000
RESERVE_HAS_TANK, RESERVE_HAS_CRAB = 0x2b11c, 0x2b120
AI_COMMAND_LISTS = 0x2ac8a                         # long per player


def _list_address(pokes, shift, player):
    table = pokes[AI_COMMAND_LISTS + shift]
    return int.from_bytes(table[4 * player:4 * player + 4], "big")


def _ore_target(rng, pokes, shift, layer, start):
    """a hex beside which the layer's route reaches within a few steps (its own hex's neighbours included)"""
    costs = _costs(pokes, shift, layer, start)
    reached = [hx for hx, cost in enumerate(costs) if 0 <= cost <= 4]
    beside = [hx for hx in range(HEXES) if any(nb in reached for nb in neighbours_of(*divmod(hx, BOARD_ROWS)))
              and hx != start[0] * BOARD_ROWS + start[1]]
    beyond = [hx for hx in range(HEXES) if all(costs[nb] >= UNREACHED for nb in neighbours_of(*divmod(hx, BOARD_ROWS)))]
    if beyond and rng.random() < 0.15:            # out of reach: no route, the errand dropped and AI_LIST_CHANGED
        return divmod(rng.choice(beyond), BOARD_ROWS)
    return divmod(rng.choice(beside), BOARD_ROWS)


@case("ai_layer_fetch_and_build", count=24, poison=False, max_insns=800_000_000)
def ai_layer_fetch_and_build(rng, shift):
    while not shift:
        pokes = _scene(rng, shift)
        player = int.from_bytes(pokes[G["current_player"] + shift], "big")
        build_type = rng.choice((CRAB, TANK))
        pokes[RESERVE_HAS_CRAB + shift] = word(1 if build_type == CRAB else rng.choice((0, 1)))
        pokes[RESERVE_HAS_TANK + shift] = word(1 if build_type == TANK else rng.choice((0, 1)))
        layers = _on_board(pokes, (LAYER,))
        layer = rng.choice(layers or [1])
        _set(pokes, layer, TYPE_FIELD, [LAYER])
        _set(pokes, layer, OWNER, [player])
        _set(pokes, layer, FLAGS, [0])
        start = (_record(pokes, layer, COL), _record(pokes, layer, ROW))
        col, row = _ore_target(rng, pokes, shift, layer, start)
        units = bytearray(pokes[UNIT_MAP])
        units[col * BOARD_ROWS + row] = rng.choice((ORE_FIRST, rng.randrange(ORE_FIRST, 0x100)))
        loaded = int(rng.random() < 0.2)
        pick = rng.random()
        if pick < 0.06:                           # dropped on sight: ...the ore gone
            units[col * BOARD_ROWS + row] = 0
        elif pick < 0.12:                         # ...the layer another player's
            _set(pokes, layer, OWNER, [player % 4 + 1])
        elif pick < 0.18:                         # ...or stuck
            _set(pokes, layer, FLAGS, [STUCK])
        elif pick < 0.24:                         # ...or the ore's hex behind another player's zone
            flags = bytearray(pokes[HEX_FLAGS])
            flags[2 * (col * BOARD_ROWS + row) + 1] |= rng.choice((0x10, 0x20, 0x40, 0x80))
            pokes[HEX_FLAGS] = bytes(flags)
        pokes[UNIT_MAP] = bytes(units)
        errand = bytes([AI_ORE_RUN, layer, col, row, loaded])
        if rng.random() < 0.15:                   # no errand: ai_plan_ore_run plans one, or finds none
            errand = b""
            if rng.random() < 0.5:                # ...none: the player has no layer left (ai_list_changed set)
                for unit in _on_board(pokes, (LAYER,)) + [layer]:
                    if _record(pokes, unit, OWNER) == player:
                        _set(pokes, unit, OWNER, [player % 4 + 1])
        pokes[_list_address(pokes, shift, player)] = errand + bytes(4)
        pokes[G["action_points"] + shift] = word(rng.choice((0, 1, 2, 3, 5, 8)))
        _settle(rng, shift, pokes, "ai_layer_fetch_and_build", [build_type])
        yield [build_type], pokes


TYPE_FIELD = 2
