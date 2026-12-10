/* The unit rules -- carrying, loading, putting down, taking, destroying, changing hands, taking off -- and the
 * transporters' click handlers, native (batch 157); verified on target by atari/splice/test_splice.py (gen_cargo.py,
 * gen_batch7, 64 and the turn batches). Records are pointers; the handlers take their selection's words by pointer. */
#include "machine.h"
#include "cargo.h"
#include "players.h"
#include "hex.h"
#include "units.h"
#include "sound.h"
#include "scores.h"
#include "arith.h"
#include "ai_script.h"
#include "cursor.h"
#include "menu.h"
#include "sched.h"
#include "panels.h"
#include "regs.h"
#include "tos.h"
#include "fmp_at.h"

/* [carrier type][item type]: the carrier may take the item off the board (take_from_hex) */
FMP_AT(0x292da) const uint8_t carry_table[CARRY_TABLE_TYPES][CARRY_TABLE_ROW] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 1},   /* a crab */
    {0, 1, 1, 0, 0, 1, 0, 1, 1, 0, 1},   /* a barge */
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1},   /* a layer */
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1},   /* an astronef */
};
/* the departing marker's path from the last turret's hex (animate_path's pixel steps, PATH_STEP_END in the x list) */
FMP_AT(0x297fe) const int16_t take_off_path_xs[TAKE_OFF_PATH_WORDS] = {
    0, 16, 16, 0, -32, -32, -24, -16, 0, 16, 24, 32, 32, 24, 24, 8, -24, -24, -32, -32, -32, -56, -56, -56, -56, -56, PATH_STEP_END,
};
FMP_AT(0x29834) const int16_t take_off_path_ys[TAKE_OFF_PATH_WORDS] = {
    -16, 0, 16, 24, -16, 0, -16, -24, -24, -24, -24, -8, 8, 24, 24, 32, 32, 24, 8, 0, -8, -56, -56, -56, -56, -56, PATH_STEP_END,
};

static int cargo_used(const uint8_t *unit, int slot)
{
    return unit[UNIT_CARGO + slot] != 0;
}

/* $1A14E: a crab takes 2 barge slots plus one per item it carries (slots 0-1), a layer 2 plus its one
 * item, anything else 1 */
int16_t barge_slots_for(const uint8_t *unit)
{
    switch (unit[UNIT_TYPE]) {
    case CRAB:
        return (int16_t)(2 + cargo_used(unit, 0) + cargo_used(unit, 1));
    case LAYER:
        return (int16_t)(2 + cargo_used(unit, 0));
    default:
        return 1;
    }
}

/* $1AF66: 0 also when the item is absent (indistinguishable from slot 0, as in the original) */
int16_t cargo_slot_of(const uint8_t *unit, int16_t item)
{
    for (int16_t slot = 0; slot < CARGO_SLOTS; slot++)
        if (unit[UNIT_CARGO + slot] == (uint16_t)item)
            return slot;
    return 0;
}

/* $1B27C: {col, row} word pairs, ended by a negative column */
uint32_t hex_in_list(int16_t col, int16_t row, const int16_t *list)
{
    for (; list[0] >= HEX_LIST_END_COL; list += 2)
        if (list[0] == col && list[1] == row)
            return 1;
    return 0;
}

/* $1B238: a barge (units 0x31..0x34) turns one sixth; anything else is left alone */
void rotate_barge(int16_t unit_no)
{
    if (unit_no < BARGE_FIRST || unit_no >= BARGE_END)
        return;
    uint8_t *facing = unit_record_at(unit_no) + UNIT_FACING;
    *facing = (uint8_t)((*facing + 1) % FACINGS);
}

/* the unit's transporter word cleared (the original's clr.w) */
static void clear_transporter(uint8_t *unit)
{
    unit[UNIT_TRANSPORTER] = 0;
    unit[UNIT_TRANSPORTER + 1] = 0;
}

/* ...or set to a unit number (a move.w of a word) */
static void set_transporter(uint8_t *unit, int16_t carrier)
{
    unit[UNIT_TRANSPORTER] = (uint8_t)((uint16_t)carrier >> 8);
    unit[UNIT_TRANSPORTER + 1] = (uint8_t)carrier;
}

/* $1A566: the first unowned unit of that type joins the builder's owner and slot (a pontoon: owner 5),
 * free, no transporter; then the reserve flags are recounted. Its number, 0 if the reserve had none. */
int16_t take_unit_from_reserve(int16_t type, const uint8_t *builder)
{
    uint8_t *unit = unit_first;
    int16_t taken = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (unit[UNIT_OWNER] || unit[UNIT_TYPE] != (uint16_t)type)
            continue;
        if (unit[UNIT_TYPE] == PONTOON) {
            unit[UNIT_SLOT] = NEUTRAL_OWNER;
            unit[UNIT_OWNER] = NEUTRAL_OWNER;
        } else {
            unit[UNIT_SLOT] = builder[UNIT_SLOT];
            unit[UNIT_OWNER] = builder[UNIT_OWNER];
        }
        unit[UNIT_FLAGS] = FLAG_FREE;
        clear_transporter(unit);
        taken = n;
        break;
    }
    count_reserve_units();
    return taken;
}

/* $1A70E: a turret becomes a wreck left on its hex (its owner slot loses a turret); any other unit is
 * wiped (no owner, no transporter, flags 1, facing 6, empty cargo) and leaves the board. Then the reserve
 * flags are recounted. */
void destroy_unit(int16_t unit_no)
{
    uint8_t *unit = unit_record_at(unit_no);
    if (unit[UNIT_TYPE] == TURRET) {
        unit[UNIT_FLAGS] = FLAGS_WRECK;
        unit_map[board_index((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW])] = (uint8_t)unit_no;
        turrets_left[unit[UNIT_SLOT]] = (int16_t)(turrets_left[unit[UNIT_SLOT]] - 1);
    } else {
        unit[UNIT_OWNER] = 0;
        unit[UNIT_SLOT] = 0;
        clear_transporter(unit);
        unit[UNIT_FLAGS] = FLAGS_GONE;
        unit[UNIT_FACING] = FACING_GONE;
        for (int slot = 0; slot < CARGO_SLOTS; slot++)
            unit[UNIT_CARGO + slot] = 0;
    }
    count_reserve_units();
}

/* $1A7A2: `player` (owner slot `slot`) takes the unit, and a crab's or barge's cargo; any alliance between
 * the old owner and the new ends; then the board's flags and the new owner's stuck flags are redone */
void change_unit_owner(uint8_t *unit, int16_t player, int16_t slot)
{
    uint8_t old = unit[UNIT_OWNER];
    alliance_matrix[old][player] = 0;
    alliance_matrix[player][old] = 0;
    unit[UNIT_SLOT] = (uint8_t)slot;
    unit[UNIT_OWNER] = (uint8_t)player;
    if (unit[UNIT_TYPE] == CRAB || unit[UNIT_TYPE] == BARGE)
        for (int i = 0; i < CARGO_SLOTS; i++) {
            uint8_t item = unit[UNIT_CARGO + i];
            if (item == 0 || item >= ORE_FIRST)
                continue;
            uint8_t *carried = unit_record_at(item);
            carried[UNIT_SLOT] = (uint8_t)slot;
            carried[UNIT_OWNER] = (uint8_t)player;
        }
    apply_tide_to_board();
    update_unit_stuck_flags(LEGACY_IMAGE, player);
}

/* $1B2B6: the hex has HEX_FLAG_HOLDS and holds `item` on the unit map or the pontoon map */
uint32_t hex_holds(int16_t col, int16_t row, int16_t item)
{
    int32_t hex = board_index(col, row);
    if (!(hex_flags[hex] & HEX_FLAG_HOLDS))       /* the original's btst on the word's low byte */
        return 0;
    return unit_map[hex] == (uint16_t)item || pontoon_map[hex] == (uint16_t)item;
}

/* $1B354: a unit's step sound, unless the step sound (sfx id 1) is still playing: sfx_00 when (col, row) holds
 * `item` (hex_holds), else sfx_04 */
void play_move_sound(int16_t col, int16_t row, int16_t item)
{
    if (sample_playing && sample_current_id == SFX_ID_STEP)
        return;
    if ((uint16_t)hex_holds(col, row, item))
        sfx_00();
    else
        sfx_04();
}

/* `item` aboard `occupant` (an item number off the unit map) if that is a unit of `player`'s, through `load`; else
 * `item` back */
static int16_t load_into_occupant(int16_t item, uint16_t occupant, int16_t player, int16_t (*load)(int16_t, uint8_t *))
{
    if (!occupant || occupant >= ORE_FIRST)
        return item;
    uint8_t *transporter = unit_record_at((int16_t)occupant);
    if (transporter[UNIT_OWNER] != (uint16_t)player)
        return item;
    return load(item, transporter);
}

/* the unit stands on (col, row): its map byte (unit or pontoon map), its hex, the board's tide redone */
static int16_t stand_at(uint8_t *map_cell, uint8_t *unit, int16_t item, int16_t col, int16_t row)
{
    *map_cell = (uint8_t)item;
    unit[UNIT_COL] = (uint8_t)col;
    unit[UNIT_ROW] = (uint8_t)row;
    apply_tide_to_board();
    return 0;
}

/* $13C18: in move mode, the item the selected unit is carrying finished with: one taken off the board (carried_from
 * 0) put down where it was taken (place_item_at); one taken out of a unit's cargo loaded back into the selected unit
 * (units DISCARD_UNIT_FIRST..LAST destroy a unit and keep ore instead). carried_item is what is left (0 when done);
 * the cursor shown (twice on the put-down path, as the original does). */
void end_unit_action(void)
{
    int16_t selected = selected_unit, carried = carried_item;
    if (action_mode != MODE_MOVE || !selected || !carried)
        return;
    if (!carried_from) {
        carried_item = place_item_at(carried_col, carried_row, carried, selected, current_player);
        set_mouse_hidden(0);
    } else {
        if (selected >= DISCARD_UNIT_FIRST && selected <= DISCARD_UNIT_LAST) {
            if (carried < ORE_FIRST)
                destroy_unit(carried);
            carried_item = ORE_FIRST;
        }
        carried = carried_item;
        uint8_t *into = unit_record_at(selected);
        carried_item = carried < ORE_FIRST ? load_unit_into(carried, into) : load_ore_into(carried, into);
    }
    set_mouse_hidden(0);
}

/* $19B14: `item` (a unit, or ore) put down at (col, row), which must be in turret_ring_hexes: ore on a hex clear of
 * the tank's barred bits (ORE_BLOCKING_FLAGS) and the other players' bits, else into a unit of `player`'s there; a
 * unit on an empty hex clear of its type's barred bits (a crab carrying unit 2 takes the super tank's), a barge also
 * needing its second hex ahead (its facing) on the board and clear, a pontoon going on the pontoon map; else into a
 * unit of `player`'s there. 0 when put down, else `item` back. `carrier` is read by nothing. */
int16_t place_item_at(int16_t col, int16_t row, int16_t item, int16_t carrier, int16_t player)
{
    (void)carrier;
    uint8_t *unit = unit_record_at(item);
    uint16_t others = (uint16_t)other_players_bits[player];
    int16_t barred = 0;
    if (item < ORE_FIRST) {
        uint8_t type = unit[UNIT_TYPE];
        if (type == CRAB && (unit[UNIT_CARGO] == CRAB_HEAVY_CARGO_UNIT || unit[UNIT_CARGO + 1] == CRAB_HEAVY_CARGO_UNIT))
            barred = (int16_t)(others | unit_terrain_masks[SUPER_TANK] | HEX_OCCUPIED);
        else
            barred = (int16_t)(unit_terrain_masks[type] | others | HEX_OCCUPIED);
    }
    if (!hex_in_list(col, row, turret_ring_hexes))
        return item;
    uint8_t *unit_cell = unit_map + board_index(col, row);
    if (item >= ORE_FIRST) {
        if (hex_flags_clear(col, row, (int16_t)(others | unit_terrain_masks[TANK] | HEX_OCCUPIED))) {
            *unit_cell = (uint8_t)item;
            apply_tide_to_board();
            return 0;
        }
        return load_into_occupant(item, *unit_cell, player, load_ore_into);
    }
    uint16_t occupant = *unit_cell;
    if (occupant)
        return load_into_occupant(item, occupant, player, load_unit_into);
    if (!hex_flags_clear(col, row, barred))
        return item;
    if (unit[UNIT_TYPE] == PONTOON)
        return stand_at(pontoon_map + board_index(col, row), unit, item, col, row);
    if (unit[UNIT_TYPE] == BARGE) {
        int16_t facing = unit[UNIT_FACING];
        if (!(uint16_t)hex_step_on_board(col, row, facing))
            return item;
        int16_t col2 = col, row2 = row;
        hex_neighbour(&col2, &row2, facing);
        if (!hex_flags_clear(col2, row2, barred))
            return item;
        unit_map[board_index(col2, row2)] = (uint8_t)item;
        unit[UNIT_COL2] = (uint8_t)col2;
        unit[UNIT_ROW2] = (uint8_t)row2;
    }
    return stand_at(unit_cell, unit, item, col, row);
}

/* $19E08: `ore` loaded into `transporter` (a record), unless it is stuck (a turret takes it even so): into the
 * astronef's hold for a turret or an astronef (ore_aboard of its slot, sfx_01 on a human's turn), the first free of
 * a crab's two slots or a barge's four (after compacting), a layer's empty slot. 0 when loaded, else `ore` back. */
int16_t load_ore_into(int16_t ore, uint8_t *transporter)
{
    uint8_t type = transporter[UNIT_TYPE];
    if ((transporter[UNIT_FLAGS] & FLAG_STUCK) && type != TURRET)
        return ore;
    int16_t slot;
    switch (type) {
    case TURRET:
    case ASTRONEF:
        ore_aboard[transporter[UNIT_SLOT]] = (int16_t)(ore_aboard[transporter[UNIT_SLOT]] + 1);
        if (!player_is_computer[current_player])
            sfx_01();
        return 0;
    case CRAB:
    case BARGE:
        compact_cargo(transporter);
        slot = first_free_cargo_slot(transporter);
        if (slot < 0 || (type == CRAB && slot >= CRAB_SLOTS))
            return ore;
        transporter[UNIT_CARGO + slot] = (uint8_t)ore;
        return 0;
    case LAYER:
        if (transporter[UNIT_CARGO])
            return ore;
        transporter[UNIT_CARGO] = (uint8_t)ore;
        return 0;
    }
    return ore;
}

/* the transporter's unit number, as the original works it out: its record's offset over 16 (ldiv_signed) */
static int16_t transporter_number(const uint8_t *transporter)
{
    return (int16_t)ldiv_signed((uint32_t)(int32_t)(transporter - unit_table), 1u << UNIT_RECORD_SHIFT);
}

/* a unit put aboard `transporter`: carried by it, stuck and carried, facing gone */
static void board_transporter(uint8_t *unit, const uint8_t *transporter)
{
    set_transporter(unit, transporter_number(transporter));
    unit[UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
    unit[UNIT_FACING] = FACING_GONE;
}

static int is_tank_class(uint8_t type)
{
    return type == TANK || type == SUPER_TANK || type == PONTOON;
}

/* a crab or a layer driven into a barge: it takes barge_slots_for's slots from `slot` (two with its own number),
 * and its cargo moves after them into the barge, each unit re-carried by the barge; 0, or `unit_no` back when the
 * barge has no room */
static int16_t load_into_barge(int16_t unit_no, uint8_t *unit, uint8_t *barge, int16_t slot)
{
    compact_cargo(unit);
    if (slot + barge_slots_for(unit) > CARGO_SLOTS)
        return unit_no;
    barge[UNIT_CARGO + slot++] = (uint8_t)unit_no;
    barge[UNIT_CARGO + slot++] = (uint8_t)unit_no;
    unit[UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
    unit[UNIT_FACING] = FACING_GONE;
    for (int16_t cargo_slot = 0; cargo_slot < CARGO_SLOTS; cargo_slot++) {
        uint8_t item = unit[UNIT_CARGO + cargo_slot];
        if (!item)
            continue;
        if (item < ORE_FIRST)
            board_transporter(unit_record_at(item), barge);
        unit[UNIT_CARGO + cargo_slot] = 0;
        barge[UNIT_CARGO + slot++] = item;
    }
    return 0;
}

/* $19F04: `unit_no` loaded into `transporter` (a record), unless that is stuck (a turret takes it even so): built
 * into the astronef's hold for a turret or an astronef (build_unit at the end of the slot's list); into the first
 * free of a crab's two slots for a tank, super tank or pontoon (stuck and carried, its facing kept); into a barge's
 * first free slot for those too, or with its cargo for a crab or a layer. 0 when loaded, else `unit_no` back. */
int16_t load_unit_into(int16_t unit_no, uint8_t *transporter)
{
    uint8_t kind = transporter[UNIT_TYPE];
    if ((transporter[UNIT_FLAGS] & FLAG_STUCK) && kind != TURRET)
        return unit_no;
    uint8_t *unit = unit_record_at(unit_no);
    int16_t slot;
    switch (kind) {
    case TURRET:
    case ASTRONEF: {
        uint8_t owner_slot = transporter[UNIT_SLOT];
        uint8_t *list = player_unit_lists[owner_slot];
        build_unit(list, unit_no, str_length((const char *)list), owner_slot);
        return 0;
    }
    case CRAB:
        compact_cargo(transporter);
        slot = first_free_cargo_slot(transporter);
        if (!is_tank_class(unit[UNIT_TYPE]) || slot < 0 || slot >= CRAB_SLOTS)
            return unit_no;
        transporter[UNIT_CARGO + slot] = (uint8_t)unit_no;
        set_transporter(unit, transporter_number(transporter));
        unit[UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
        return 0;
    case BARGE:
        compact_cargo(transporter);
        slot = first_free_cargo_slot(transporter);
        if (slot < 0)
            return unit_no;
        if (is_tank_class(unit[UNIT_TYPE])) {
            transporter[UNIT_CARGO + slot] = (uint8_t)unit_no;
            board_transporter(unit, transporter);
            return 0;
        }
        if (unit[UNIT_TYPE] == CRAB || unit[UNIT_TYPE] == LAYER)
            return load_into_barge(unit_no, unit, transporter, slot);
        return unit_no;
    }
    return unit_no;
}

/* $13CE8: the selected unit's action finished (end_unit_action), the selection dropped, `mode` set */
void deselect_unit(int16_t mode)
{
    end_unit_action();
    selected_unit = 0;
    set_action_mode(LEGACY_IMAGE, mode);
}

static void spend_one_action_point(void)
{
    action_points = (int16_t)(action_points - 1);
}

/* a click on cargo slot `slot` of `unit_no`: the carried item put in if the slot is empty (a unit carried, stuck and
 * facing gone; a point spent unless it came out of this unit, a pontoon also lifted off the board), with sfx_04_b;
 * or, carrying nothing, the slot's item taken out (a unit freed) from this unit. The carried item, 0 once put in. */
static int16_t cargo_slot_click(int16_t unit_no, int16_t slot, int16_t carried)
{
    uint8_t *cell = unit_record_at(unit_no) + UNIT_CARGO + slot;
    if (!carried) {
        if (!*cell)
            return carried;
        carried = *cell;
        *cell = 0;
        if (carried < ORE_FIRST) {
            uint8_t *item = unit_record_at(carried);
            clear_transporter(item);
            item[UNIT_FLAGS] = FLAG_FREE;
        }
        carried_from = unit_no;
        return carried;
    }
    if (*cell)
        return carried;
    *cell = (uint8_t)carried;
    int from_elsewhere = carried_from != unit_no;
    if (carried < ORE_FIRST) {
        uint8_t *item = unit_record_at(carried);
        set_transporter(item, unit_no);
        item[UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
        item[UNIT_FACING] = FACING_GONE;
        if (from_elsewhere && item[UNIT_TYPE] == PONTOON)
            remove_item_at(item);
    }
    if (from_elsewhere)
        spend_one_action_point();
    sfx_04_b();
    return 0;
}

/* how a transporter's panel and board clicks differ by type (handle_crab_click, handle_layer_click) */
struct click_rules {
    int16_t slot_buttons;                                       /* panel buttons 0..slot_buttons-1 are slot clicks */
    int16_t (*slot_click)(int16_t unit_no, int16_t slot, int16_t carried);
    int16_t (*own_hex_slot)(const uint8_t *unit);              /* a click on its own hex: that slot's click, or -1 */
    void (*put_down)(int16_t col, int16_t row, int16_t item);  /* an item from a unit put down */
};

/* carrying nothing, the item at (col, row) taken (take_from_hex) and its hex noted; carried_from 0 (off the board) */
static int16_t take_item_at(int16_t unit_no, int16_t col, int16_t row)
{
    int16_t carried = take_from_hex(col, row, unit_no, current_player);
    if (carried) {
        carried_col = col;
        carried_row = row;
    }
    carried_from = 0;
    return carried;
}

/* a board click at (x, y) for `unit_no` (a transporter) carrying `carried`: carrying nothing, the item there taken
 * (take_from_hex, its hex noted); else a click on its own hex may be a slot's click; else the item put down
 * (place_item_at) -- anywhere, with the rules' put_down, when it came out of a unit, or only back where it was taken
 * (sfx_04) from the board. The carried item after. */
static int16_t board_click(int16_t unit_no, int16_t carried, int16_t x, int16_t y, const struct click_rules *rules)
{
    const uint8_t *unit = unit_record_at(unit_no);
    int16_t col, row;
    hex_at_screen(x, y, view_col, &col, &row);
    int16_t player = current_player, slot;
    if (!carried) {
        carried = take_item_at(unit_no, col, row);
    } else if ((int8_t)unit[UNIT_COL] == col && (int8_t)unit[UNIT_ROW] == row && (slot = rules->own_hex_slot(unit)) >= 0) {
        carried = rules->slot_click(unit_no, slot, carried);
    } else if (carried_from) {
        int16_t item = carried;
        carried = place_item_at(col, row, carried, unit_no, player);
        if (!carried)
            rules->put_down(col, row, item);
    } else if (col == carried_col && row == carried_row) {
        carried = place_item_at(col, row, carried, unit_no, player);
        if (!carried)
            sfx_04();
    }
    return carried;
}

/* a click at (x, y) while `*unit_ref` (a transporter) is selected with `*carried_ref` in hand, both updated. On its
 * panel (when shown): the slot buttons, the panel dragged, or closed (carrying nothing: no unit, mode 0); else a
 * board click. */
static void transporter_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *panel_x_ref, int16_t *panel_y_ref, int16_t x, int16_t y,
                              const struct click_rules *rules)
{
    int16_t unit_no = *unit_ref, carried = *carried_ref;
    int16_t button = find_rect_at(x, y, unit_panel_rects);
    if (button >= 0 && status_panel_shown) {
        if (button < rules->slot_buttons)
            carried = rules->slot_click(unit_no, button, carried);
        else if (button == UNIT_BUTTON_DRAG)
            drag_unit_panel(unit_no, panel_x_ref, panel_y_ref, x, y, 0);
        else if (button == UNIT_BUTTON_CLOSE && !carried) {
            unit_no = 0;
            set_action_mode(LEGACY_IMAGE, 0);
        }
    } else {
        carried = board_click(unit_no, carried, x, y, rules);
    }
    *unit_ref = unit_no;
    *carried_ref = carried;
}

/* a crab: its free slot when among its first two */
static int16_t crab_own_hex_slot(const uint8_t *unit)
{
    int16_t slot = first_free_cargo_slot(unit);
    return slot >= 0 && slot < CRAB_SLOTS ? slot : -1;
}

/* a crab's item from a unit put down: a point spent, the step sound */
static void crab_put_down(int16_t col, int16_t row, int16_t item)
{
    spend_one_action_point();
    play_move_sound(col, row, item);
}

/* $196EE: a click while a crab is selected (transporter_click): cargo slots 0-1 */
void handle_crab_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *panel_x_ref, int16_t *panel_y_ref, int16_t x, int16_t y)
{
    static const struct click_rules crab = { CRAB_SLOTS, cargo_slot_click, crab_own_hex_slot, crab_put_down };
    transporter_click(unit_ref, carried_ref, panel_x_ref, panel_y_ref, x, y, &crab);
}

/* a layer panel click on its one slot (`button` 0-3: ore, a tank, a pontoon, a crab): the carried item put in if the
 * slot is empty -- turned into ore, a unit destroyed, a point spent for ore from elsewhere -- with sfx_04_b; or,
 * carrying nothing and the slot full, its ore taken out as ore or built into a unit from the reserve (when the
 * reserve has one), from this unit. The carried item, 0 once put in. */
static int16_t layer_slot_click(int16_t unit_no, int16_t button, int16_t carried)
{
    uint8_t *unit = unit_record_at(unit_no);
    if (carried) {
        if (unit[UNIT_CARGO])
            return carried;
        if (carried < ORE_FIRST)
            destroy_unit(carried);
        else if (carried_from != unit_no)
            spend_one_action_point();
        unit[UNIT_CARGO] = ORE_FIRST;
        sfx_04_b();
        return 0;
    }
    if (!unit[UNIT_CARGO])
        return carried;
    const int16_t *in_reserve = 0;
    int16_t type = 0;
    switch (button) {
    case LAYER_BUTTON_ORE:
        break;
    case LAYER_BUTTON_TANK:
        in_reserve = &reserve_has_tank, type = TANK;
        break;
    case LAYER_BUTTON_PONTOON:
        in_reserve = &reserve_has_pontoon, type = PONTOON;
        break;
    case LAYER_BUTTON_CRAB:
        in_reserve = &reserve_has_crab, type = CRAB;
        break;
    }
    if (!type)
        carried = ORE_FIRST;
    else if (*in_reserve)
        carried = take_unit_from_reserve(type, unit);
    else
        return carried;
    unit[UNIT_CARGO] = 0;
    carried_from = unit_no;
    return carried;
}

/* a layer: its own hex is its slot (button 0's click) when that is free */
static int16_t layer_own_hex_slot(const uint8_t *unit)
{
    return first_free_cargo_slot(unit) == 0 ? LAYER_BUTTON_ORE : -1;
}

/* a layer's item from a unit put down: sfx_10 for a unit, sfx_04 for ore, then a point spent */
static void layer_put_down(int16_t col, int16_t row, int16_t item)
{
    (void)col, (void)row;
    if (item < ORE_FIRST)
        sfx_10();
    else
        sfx_04();
    spend_one_action_point();
}

/* $1A304: a click while a layer is selected (transporter_click): its one slot by panel buttons 0-3 */
void handle_layer_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *panel_x_ref, int16_t *panel_y_ref, int16_t x, int16_t y)
{
    static const struct click_rules layer = { LAYER_SLOT_BUTTONS, layer_slot_click, layer_own_hex_slot, layer_put_down };
    transporter_click(unit_ref, carried_ref, panel_x_ref, panel_y_ref, x, y, &layer);
}

/* `item` (a unit or ore) loaded into `into` (load_unit_into / load_ore_into); 0 once in, else `item` */
static int16_t load_item_into(int16_t item, uint8_t *into)
{
    return item < ORE_FIRST ? load_unit_into(item, into) : load_ore_into(item, into);
}

/* a barge slot click (`slot` 0-3). Carrying an item: it is loaded into the barge (load_unit_into / load_ore_into);
 * if it came from elsewhere and went in, a point is spent with sfx_04_b (after sfx_none for ore, a pontoon lifted
 * off the board). `locked`, the slot's item is loaded into the carried unit instead (none for ore in hand).
 * Carrying nothing (and not locked): the slot's item taken out from this unit, a unit freed -- a crab or layer also
 * clearing the slot after the one cargo_slot_of finds it in, and that slot cleared instead of `slot`. The carried
 * item after. */
static int16_t barge_slot_click_at(int16_t unit_no, int16_t slot, int16_t carried, int16_t locked)
{
    uint8_t *unit = unit_record_at(unit_no), *cell = unit + UNIT_CARGO + slot;
    if (carried) {
        int16_t item = carried;
        if (locked) {
            if (item >= ORE_FIRST || !*cell)
                return carried;
            if (!load_item_into(*cell, unit_record_at(item)))
                *cell = 0;
            return carried;
        }
        carried = load_item_into(item, unit);
        if (carried_from != unit_no && !carried) {
            if (item >= ORE_FIRST)
                sfx_none();
            else if (unit_record_at(item)[UNIT_TYPE] == PONTOON)
                remove_item_at(unit_record_at(item));
            sfx_04_b();
            spend_one_action_point();
        }
        return carried;
    }
    if (locked || !*cell)
        return carried;
    carried = *cell;
    if (carried < ORE_FIRST) {
        uint8_t *item = unit_record_at(carried);
        clear_transporter(item);
        item[UNIT_FLAGS] = FLAG_FREE;
        if (item[UNIT_TYPE] == CRAB || item[UNIT_TYPE] == LAYER) {
            slot = cargo_slot_of(unit, carried);
            unit[UNIT_CARGO + (int16_t)(slot + 1)] = 0;
        }
    }
    unit[UNIT_CARGO + slot] = 0;
    carried_from = unit_no;
    return carried;
}

/* board clicks reach a barge's slots only unlocked */
static int16_t barge_slot_click(int16_t unit_no, int16_t slot, int16_t carried)
{
    return barge_slot_click_at(unit_no, slot, carried, 0);
}

/* a barge: its own hex is its first free slot's click */
static int16_t barge_own_hex_slot(const uint8_t *unit)
{
    return first_free_cargo_slot(unit);
}

/* $1A848: a click while a barge is selected, its cargo compacted first: its four slots by panel buttons 0-3, the
 * panel dragged, or closed (carrying nothing: no unit, carried_from cleared, mode 0); else, unless `locked`, a board
 * click (board_click, its put-down effect the crab's) */
void handle_barge_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *panel_x_ref, int16_t *panel_y_ref, int16_t x, int16_t y,
                        int16_t locked)
{
    static const struct click_rules barge = { CARGO_SLOTS, barge_slot_click, barge_own_hex_slot, crab_put_down };
    int16_t unit_no = *unit_ref, carried = *carried_ref;
    compact_cargo(unit_record_at(unit_no));
    int16_t button = find_rect_at(x, y, unit_panel_rects);
    if (button >= 0 && status_panel_shown) {
        if (button < CARGO_SLOTS)
            carried = barge_slot_click_at(unit_no, button, carried, locked);
        else if (button == UNIT_BUTTON_DRAG)
            drag_unit_panel(unit_no, panel_x_ref, panel_y_ref, x, y, 0);
        else if (button == UNIT_BUTTON_CLOSE && !carried) {
            unit_no = 0;
            carried_from = 0;
            set_action_mode(LEGACY_IMAGE, 0);
        }
    } else if (!locked) {
        carried = board_click(unit_no, carried, x, y, &barge);
    }
    *unit_ref = unit_no;
    *carried_ref = carried;
}

/* an astronef hold click at list entry `entry` (a panel button 0-3 past the list's scroll, or the list's end).
 * Carrying an item: it is loaded into the astronef (load_unit_into: built into the hold / load_ore_into); if it came
 * from elsewhere and went in, a point is spent -- sfx_01 for ore, else sfx_04_b and a pontoon lifted off the board.
 * `locked`, the entry's unit is loaded into the carried unit instead (none for ore in hand), and leaves the list.
 * Carrying nothing (and not locked): the entry taken out of the hold list, a unit freed, from this unit. The carried
 * item after. */
static int16_t hold_click(int16_t unit_no, int16_t entry, int16_t carried, int16_t locked)
{
    uint8_t *astronef = unit_record_at(unit_no);
    uint8_t slot = astronef[UNIT_SLOT], *cell = player_unit_lists[slot] + entry;
    if (carried) {
        int16_t item = carried;
        if (locked) {
            if (item >= ORE_FIRST || !*cell)
                return carried;
            if (!load_unit_into(*cell, unit_record_at(item))) {
                *cell = 0;
                player_hold_counts[slot] = (int16_t)(player_hold_counts[slot] - 1);
            }
            return carried;
        }
        carried = load_item_into(item, astronef);
        if (carried_from != unit_no && !carried) {
            if (item >= ORE_FIRST) {
                sfx_01();
            } else {
                sfx_04_b();
                if (unit_record_at(item)[UNIT_TYPE] == PONTOON)
                    remove_item_at(unit_record_at(item));
            }
            spend_one_action_point();
        }
        return carried;
    }
    if (locked || !*cell)
        return carried;
    carried = *cell;
    if (carried < ORE_FIRST) {
        uint8_t *item = unit_record_at(carried);
        clear_transporter(item);
        item[UNIT_FLAGS] = FLAG_FREE;
    }
    *cell = 0;
    player_hold_counts[slot] = (int16_t)(player_hold_counts[slot] - 1);
    carried_from = unit_no;
    return carried;
}

/* the astronef or one of its slot's three turrets stands on (col, row) */
static int on_astronef(const uint8_t *astronef, int16_t col, int16_t row)
{
    if ((int8_t)astronef[UNIT_COL] == col && (int8_t)astronef[UNIT_ROW] == row)
        return 1;
    const int16_t *turrets = player_turrets[astronef[UNIT_SLOT]];
    for (int16_t turret = 0; turret < TURRETS_PER_ASTRONEF; turret++) {
        const uint8_t *unit = unit_record_at(turrets[turret]);
        if ((int8_t)unit[UNIT_COL] == col && (int8_t)unit[UNIT_ROW] == row)
            return 1;
    }
    return 0;
}

/* $1AB62: a click while an astronef is selected, `*scroll_ref` its hold list's scroll. On its panel (when shown; the
 * forced scroll flags turn any click into buttons 5 / 6): list entries by buttons 0-3 past the scroll (hold_click),
 * the scroll down / up (to 0 .. HOLD_LIST_LAST), the panel dragged (with the scroll), closed (carrying nothing: no
 * unit, carried_from cleared, mode 0), or ore_tally_only's low bit toggled (9). Off the panel, `locked`: the carried
 * barge rotated. Else on the board: carrying nothing, the item there taken (its hex and facing noted); a click on the
 * astronef or its turrets puts the item at the hold list's end (the scroll set there); else the item put down
 * (place_item_at) -- anywhere, a point spent with the step sound, when it came out of a unit, or only back where it
 * was taken from the board (sfx_04), a barge only if still facing as it was taken. */
void handle_astronef_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *scroll_ref, int16_t *panel_x_ref, int16_t *panel_y_ref,
                           int16_t x, int16_t y, int16_t locked)
{
    int16_t unit_no = *unit_ref, carried = *carried_ref;
    uint8_t *astronef = unit_record_at(unit_no);
    const uint8_t *list = player_unit_lists[astronef[UNIT_SLOT]];
    int16_t button = find_rect_at(x, y, unit_panel_rects);
    if (list_force_scroll_down)
        button = UNIT_BUTTON_SCROLL_DOWN;
    else if (list_force_scroll_up)
        button = UNIT_BUTTON_SCROLL_UP;
    int16_t scroll = *scroll_ref;
    if (button >= 0 && status_panel_shown) {
        if (button < HOLD_SLOT_BUTTONS)
            carried = hold_click(unit_no, (int16_t)(button + scroll), carried, locked);
        else if (button == UNIT_BUTTON_SCROLL_DOWN && scroll > 0)
            *scroll_ref = (int16_t)(scroll - 1);
        else if (button == UNIT_BUTTON_SCROLL_UP && scroll < HOLD_LIST_LAST)
            *scroll_ref = (int16_t)(scroll + 1);
        else if (button == UNIT_BUTTON_DRAG)
            drag_unit_panel(unit_no, panel_x_ref, panel_y_ref, x, y, scroll);
        else if (button == UNIT_BUTTON_CLOSE && !carried) {
            unit_no = 0;
            carried_from = 0;
            set_action_mode(LEGACY_IMAGE, 0);
        } else if (button == UNIT_BUTTON_TOGGLE)
            ore_tally_only ^= 1;                         /* the original's bchg on the word's low byte */
    } else if (locked) {
        rotate_barge(carried);
    } else {
        int16_t col, row;
        hex_at_screen(x, y, view_col, &col, &row);
        int16_t player = current_player;
        if (!carried) {
            carried = take_item_at(unit_no, col, row);
            if (carried)
                carried_facing = unit_record_at(carried)[UNIT_FACING];
        } else if (on_astronef(astronef, col, row)) {
            int16_t end = str_length((const char *)list);
            *scroll_ref = end;
            carried = hold_click(unit_no, end, carried, locked);
        } else if (carried_from) {
            int16_t item = carried;
            carried = place_item_at(col, row, carried, unit_no, player);
            if (!carried)
                crab_put_down(col, row, item);
        } else if (col == carried_col && row == carried_row) {
            int turned = carried >= BARGE_FIRST && carried < BARGE_END
                         && unit_record_at(carried)[UNIT_FACING] != (uint16_t)carried_facing;
            if (!turned)
                carried = place_item_at(col, row, carried, unit_no, player);
            if (!carried)
                sfx_04();
        }
    }
    *unit_ref = unit_no;
    *carried_ref = carried;
}

/* astronef_take_off's busy-wait on sample_playing after sfx_12_short_b: the original's re-read of it */
#define TAKE_OFF_SAMPLE_WAIT_PC 0x13dfcu

/* the unit's hex on the unit map emptied (the original's col * 24 through lmul32, the col signed) */
static void clear_unit_hex(const uint8_t *unit)
{
    unit_map[board_index((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW])] = 0;
}

/* $13D04: `astronef` (a record) takes off: its owner noted for its slot (astronef_owner_at_start), the owner's
 * tallies gaining the hold's ore and its units (the hold list's, the turrets left and the astronef itself); the
 * astronef and its slot's three turrets leave the board, the tide redone; the take-off sounds (the first waited out),
 * then the last turret's landing marker animated along take_off_path_xs / _ys from its hex. The marker's orientation is
 * the original's d6, which it never sets: its caller's (include/regs.h). */
void astronef_take_off(uint8_t *astronef)
{
    uint8_t slot = astronef[UNIT_SLOT], owner = astronef[UNIT_OWNER];
    astronef_owner_at_start[slot] = owner;
    player_ore_aboard[owner] = (int16_t)(player_ore_aboard[owner] + ore_aboard[slot]);
    int16_t listed = count_unit_list(player_unit_lists[slot]);
    /* the original pushes the record's long address where count_turrets_left takes a word player: it reads the
     * address's high word */
    int16_t turrets = count_turrets_left((int16_t)(LEGACY_ADDRESS(astronef) >> 16));
    player_units_aboard[owner] = (int16_t)(player_units_aboard[owner] + listed + turrets + 1);
    clear_unit_hex(astronef);
    astronef[UNIT_OWNER] = 0;
    uint8_t *turret = astronef;
    for (int16_t n = 0; n < TURRETS_PER_ASTRONEF; n++) {
        turret = unit_record_at(player_turrets[slot][n]);
        turret[UNIT_OWNER] = 0;
        clear_unit_hex(turret);
    }
    apply_tide_to_board();
    sfx_12_short_b();
    uint16_t playing;
    do
        if (!sched_poll16(LOW_MEMORY, LEGACY_ADDRESS(&sample_playing), TAKE_OFF_SAMPLE_WAIT_PC, &playing))
            return;
    while (playing);
    sfx_12();
    int16_t turret_no = transporter_number(turret);
    int16_t col = (int8_t)turret[UNIT_COL], row = (int8_t)turret[UNIT_ROW];
    animate_path(hex_screen_x(col, row), hex_screen_y(col), turret_no, reg_low(fmp_regs.d6), take_off_path_xs, take_off_path_ys, 0);
    stop_looping_sample();
}

/* $21498: every astronef the current (computer) player owns takes off, in unit order: the view centred on it and
 * the board redrawn first (astronef_take_off clears its owner, so the walk moves on) */
void computer_take_off(void)
{
    uint8_t *unit = unit_first;
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += 1u << UNIT_RECORD_SHIFT)
        if (unit[UNIT_TYPE] == ASTRONEF && unit[UNIT_OWNER] == (uint16_t)current_player) {
            center_view_on((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]);
            redraw_board();
            astronef_take_off(unit);
        }
}

/* $1995E: `mover` (unit number) takes what is at (col, row), if the hex is in the near ring (near_ring_hexes)
 * and enterable (hex_flags_clear against the player's blocking bits and the item's type mask; ore uses the
 * tank's): ore; a unit of the player that is not stuck and that the mover may carry (carry_table; a barge
 * leaves both its hexes); else, on an empty hex, a pontoon (not for a layer). The item leaves its map, the
 * board's flags are redone, and its number is returned; 0 when nothing was taken. */
int16_t take_from_hex(int16_t col, int16_t row, int16_t mover_no, int16_t player)
{
    int32_t hex = board_index(col, row);
    int16_t item = unit_map[hex];
    uint16_t others = (uint16_t)other_players_bits[player];
    const uint8_t *record = unit_record_at(item);
    int16_t barred = (int16_t)(item >= ORE_FIRST ? others | unit_terrain_masks[TANK] : unit_terrain_masks[record[UNIT_TYPE]] | others);
    const uint8_t *mover = unit_record_at(mover_no);
    if (!(uint16_t)hex_in_list(col, row, near_ring_hexes) || !(uint16_t)hex_flags_clear(col, row, barred))
        return 0;
    if (item < ORE_FIRST) {
        if (item == 0 || record[UNIT_OWNER] != (uint16_t)player || (record[UNIT_FLAGS] & FLAG_STUCK)) {
            uint8_t *pontoon_at = pontoon_map + hex, pontoon = *pontoon_at;
            if (!pontoon || item != 0 || mover[UNIT_TYPE] == LAYER)
                return 0;
            *pontoon_at = 0;
            apply_tide_to_board();
            return pontoon;
        }
        if (!carry_table[mover[UNIT_TYPE]][record[UNIT_TYPE]])
            return 0;
        if (record[UNIT_TYPE] == BARGE) {
            clear_unit_hex(record);
            unit_map[board_index((int8_t)record[UNIT_COL2], (int8_t)record[UNIT_ROW2])] = 0;
        }
    }
    unit_map[hex] = 0;
    apply_tide_to_board();
    return item;
}

/* $17E00: whatever stands on the unit's hex is destroyed and cleared off the map, then the pontoons left
 * unconnected sink */
void remove_item_at(const uint8_t *unit)
{
    uint8_t *hex = unit_map + board_index((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]);
    if (*hex) {
        destroy_unit(*hex);
        *hex = 0;
    }
    drop_unconnected_pontoons();
}

/* $1A5D4: what is at (col, row) destroyed: ore is cleared off the map; when a pontoon lies there, what stands on
 * the pontoon's hex goes (remove_item_at), the hex is cleared and the reserve recounted; else the unit, with
 * every unit in its hold, and both of a barge's hexes. Then the tide is applied to the board again and the current
 * player's units re-checked. */
void destroy_item_at(int16_t col, int16_t row, int16_t item)
{
    int32_t offset = board_index(col, row);
    if (item >= ORE_FIRST) {
        unit_map[offset] = 0;
    } else if (pontoon_map[offset]) {
        uint8_t *pontoon_hex = pontoon_map + offset;
        const uint8_t *pontoon = unit_record_at(*pontoon_hex);
        *pontoon_hex = 0;
        remove_item_at(pontoon);
        unit_map[offset] = 0;
        count_reserve_units();
    } else {
        const uint8_t *unit = unit_record_at(item);
        for (int slot = 0; slot < CARGO_SLOTS; slot++) {
            uint8_t cargo = unit[UNIT_CARGO + slot];
            if (cargo && cargo < ORE_FIRST)
                destroy_unit(cargo);
        }
        if (unit[UNIT_TYPE] == BARGE) {
            clear_unit_hex(unit);
            unit_map[board_index((int8_t)unit[UNIT_COL2], (int8_t)unit[UNIT_ROW2])] = 0;
        }
        unit_map[offset] = 0;
        destroy_unit(item);
    }
    apply_tide_to_board();
    update_unit_stuck_flags(LEGACY_IMAGE, current_player);
}
