/* actions module helpers, verified against the original by test/test_catalog.py (gen_cargo.py). */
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

static int cargo_used(const uint8_t *image, uint32_t unit, int slot)
{
    return image[unit + UNIT_CARGO + (uint32_t)slot] != 0;
}

/* $1A14E: a crab takes 2 barge slots plus one per item it carries (slots 0-1), a layer 2 plus its one
 * item, anything else 1 */
int16_t barge_slots_for(uint8_t *image, uint32_t unit)
{
    switch (image[unit + UNIT_TYPE]) {
    case CRAB:
        return (int16_t)(2 + cargo_used(image, unit, 0) + cargo_used(image, unit, 1));
    case LAYER:
        return (int16_t)(2 + cargo_used(image, unit, 0));
    default:
        return 1;
    }
}

/* $1AF66: 0 also when the item is absent (indistinguishable from slot 0, as in the original) */
int16_t cargo_slot_of(uint8_t *image, uint32_t unit, int16_t item)
{
    for (int16_t slot = 0; slot < CARGO_SLOTS; slot++)
        if (image[unit + UNIT_CARGO + (uint32_t)slot] == (uint16_t)item)
            return slot;
    return 0;
}

/* $1B27C: {col, row} word pairs, ended by a negative column */
uint32_t hex_in_list(uint8_t *image, int16_t col, int16_t row, uint32_t list)
{
    for (; (int16_t)be16(image + list) >= HEX_LIST_END_COL; list += 4)
        if ((int16_t)be16(image + list) == col && (int16_t)be16(image + list + 2) == row)
            return 1;
    return 0;
}

/* $1B238: a barge (units 0x31..0x34) turns one sixth; anything else is left alone */
void rotate_barge(uint8_t *image, int16_t unit_no)
{
    if (unit_no < BARGE_FIRST || unit_no >= BARGE_END)
        return;
    uint8_t *facing = image + be32(image + UNIT_TABLE_PTR) + ((uint32_t)unit_no << UNIT_RECORD_SHIFT) + UNIT_FACING;
    *facing = (uint8_t)((*facing + 1) % FACINGS);
}

/* $1A566: the first unowned unit of that type joins the builder's owner and slot (a pontoon: owner 5),
 * free, no transporter; then the reserve flags are recounted. Its number, 0 if the reserve had none. */
int16_t take_unit_from_reserve(uint8_t *image, int16_t type, uint32_t builder)
{
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    int16_t taken = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (image[unit + UNIT_OWNER] || image[unit + UNIT_TYPE] != (uint16_t)type)
            continue;
        if (image[unit + UNIT_TYPE] == PONTOON) {
            image[unit + UNIT_SLOT] = NEUTRAL_OWNER;
            image[unit + UNIT_OWNER] = NEUTRAL_OWNER;
        } else {
            image[unit + UNIT_SLOT] = image[builder + UNIT_SLOT];
            image[unit + UNIT_OWNER] = image[builder + UNIT_OWNER];
        }
        image[unit + UNIT_FLAGS] = FLAG_FREE;
        wr16(image + unit + UNIT_TRANSPORTER, 0);
        taken = n;
        break;
    }
    count_reserve_units(image);
    return taken;
}

/* $1A70E: a turret becomes a wreck left on its hex (its owner slot loses a turret); any other unit is
 * wiped (no owner, no transporter, flags 1, facing 6, empty cargo) and leaves the board. Then the reserve
 * flags are recounted. */
void destroy_unit(uint8_t *image, int16_t unit_no)
{
    uint32_t unit = unit_record(image, unit_no);
    if (image[unit + UNIT_TYPE] == TURRET) {
        image[unit + UNIT_FLAGS] = FLAGS_WRECK;
        int32_t hex = (int32_t)(int8_t)image[unit + UNIT_COL] * BOARD_ROWS + (int8_t)image[unit + UNIT_ROW];
        image[be32(image + UNIT_MAP_PTR) + (uint32_t)hex] = (uint8_t)unit_no;
        uint32_t left = TURRETS_LEFT + 2u * image[unit + UNIT_SLOT];
        wr16(image + left, (uint16_t)(be16(image + left) - 1));
    } else {
        image[unit + UNIT_OWNER] = 0;
        image[unit + UNIT_SLOT] = 0;
        wr16(image + unit + UNIT_TRANSPORTER, 0);
        image[unit + UNIT_FLAGS] = FLAGS_GONE;
        image[unit + UNIT_FACING] = FACING_GONE;
        for (int slot = 0; slot < CARGO_SLOTS; slot++)
            image[unit + UNIT_CARGO + (uint32_t)slot] = 0;
    }
    count_reserve_units(image);
}

/* $1A7A2: `player` (owner slot `slot`) takes the unit, and a crab's or barge's cargo; any alliance between
 * the old owner and the new ends; then the board's flags and the new owner's stuck flags are redone */
void change_unit_owner(uint8_t *image, uint32_t unit, int16_t player, int16_t slot)
{
    uint8_t old = image[unit + UNIT_OWNER];
    wr16(image + (ALLIANCE_MATRIX + (uint32_t)old * ALLIANCE_ROW_BYTES + (uint32_t)((int32_t)player * 2)), 0);
    wr16(image + (ALLIANCE_MATRIX + (uint32_t)((int32_t)player * ALLIANCE_ROW_BYTES) + 2u * old), 0);
    image[unit + UNIT_SLOT] = (uint8_t)slot;
    image[unit + UNIT_OWNER] = (uint8_t)player;
    if (image[unit + UNIT_TYPE] == CRAB || image[unit + UNIT_TYPE] == BARGE)
        for (uint32_t i = 0; i < CARGO_SLOTS; i++) {
            uint8_t item = image[unit + UNIT_CARGO + i];
            if (item == 0 || item >= ORE_FIRST)
                continue;
            uint32_t carried = unit_record(image, item);
            image[carried + UNIT_SLOT] = (uint8_t)slot;
            image[carried + UNIT_OWNER] = (uint8_t)player;
        }
    apply_tide_to_board(image);
    update_unit_stuck_flags(image, player);
}

/* $1B2B6: the hex has HEX_FLAG_HOLDS and holds `item` on the unit map or the pontoon map */
uint32_t hex_holds(uint8_t *image, int16_t col, int16_t row, int16_t item)
{
    int32_t hex = (int32_t)col * BOARD_ROWS + row;
    if (!(image[be32(image + HEX_FLAGS_PTR) + (uint32_t)hex * HEX_FLAG_BYTES + 1] & HEX_FLAG_HOLDS))
        return 0;
    return image[be32(image + UNIT_MAP_PTR) + (uint32_t)hex] == (uint16_t)item
        || image[be32(image + PONTOON_MAP_PTR) + (uint32_t)hex] == (uint16_t)item;
}

/* $1B354: a unit's step sound, unless the step sound (sfx id 1) is still playing: sfx_00 when (col, row) holds
 * `item` (hex_holds), else sfx_04 */
void play_move_sound(uint8_t *image, int16_t col, int16_t row, int16_t item)
{
    if (be16(image + SAMPLE_PLAYING) && (int16_t)be16(image + SAMPLE_CURRENT_ID) == SFX_ID_STEP)
        return;
    if ((uint16_t)hex_holds(image, col, row, item))
        sfx_00(image);
    else
        sfx_04(image);
}

/* `item` aboard `occupant` (an item number off the unit map) if that is a unit of `player`'s, through `load`; else
 * `item` back */
static int16_t load_into_occupant(uint8_t *image, int16_t item, uint16_t occupant, int16_t player,
                                  int16_t (*load)(uint8_t *, int16_t, uint32_t))
{
    if (!occupant || occupant >= ORE_FIRST)
        return item;
    uint32_t transporter = unit_record(image, (int16_t)occupant);
    if (image[transporter + UNIT_OWNER] != (uint16_t)player)
        return item;
    return load(image, item, transporter);
}

/* the unit stands on (col, row): its map byte (unit or pontoon map), its hex, the board's tide redone */
static int16_t stand_at(uint8_t *image, uint32_t map_cell, uint32_t unit, int16_t item, int16_t col, int16_t row)
{
    image[map_cell] = (uint8_t)item;
    image[unit + UNIT_COL] = (uint8_t)col;
    image[unit + UNIT_ROW] = (uint8_t)row;
    apply_tide_to_board(image);
    return 0;
}

/* $13C18: in move mode, the item the selected unit is carrying finished with: one taken off the board (CARRIED_FROM
 * 0) put down where it was taken (place_item_at); one taken out of a unit's cargo loaded back into the selected unit
 * (units DISCARD_UNIT_FIRST..LAST destroy a unit and keep ore instead). CARRIED_ITEM is what is left (0 when done);
 * the cursor shown (twice on the put-down path, as the original does). */
void end_unit_action(uint8_t *image)
{
    int16_t selected = (int16_t)be16(image + SELECTED_UNIT), carried = (int16_t)be16(image + CARRIED_ITEM);
    if ((int16_t)be16(image + ACTION_MODE) != MODE_MOVE || !selected || !carried)
        return;
    if (!be16(image + CARRIED_FROM)) {
        carried = place_item_at(image, (int16_t)be16(image + CARRIED_COL), (int16_t)be16(image + CARRIED_ROW), carried, selected,
                                (int16_t)be16(image + CURRENT_PLAYER));
        wr16(image + CARRIED_ITEM, (uint16_t)carried);
        set_mouse_hidden(image, 0);
    } else {
        if (selected >= DISCARD_UNIT_FIRST && selected <= DISCARD_UNIT_LAST) {
            if (carried < ORE_FIRST)
                destroy_unit(image, carried);
            wr16(image + CARRIED_ITEM, ORE_FIRST);
        }
        carried = (int16_t)be16(image + CARRIED_ITEM);
        uint32_t into = unit_record(image, selected);
        wr16(image + CARRIED_ITEM, (uint16_t)(carried < ORE_FIRST ? load_unit_into(image, carried, into) : load_ore_into(image, carried, into)));
    }
    set_mouse_hidden(image, 0);
}

/* $19B14: `item` (a unit, or ore) put down at (col, row), which must be in TURRET_RING_HEXES: ore on a hex clear of
 * ORE_BLOCKING_FLAGS (and the other players' bits), else into a unit of `player`'s there; a unit on an empty hex
 * clear of its type's barred bits (a crab carrying unit 2 takes the super tank's), a barge also needing its second
 * hex ahead (its facing) on the board and clear, a pontoon going on the pontoon map; else into a unit of `player`'s
 * there. 0 when put down, else `item` back. `carrier` is read by nothing. */
int16_t place_item_at(uint8_t *image, int16_t col, int16_t row, int16_t item, int16_t carrier, int16_t player)
{
    (void)carrier;
    uint32_t unit = unit_record(image, item);
    uint16_t others = be16(image + (OTHER_PLAYERS_BITS + (uint32_t)((int32_t)player * 2)));
    int16_t barred = 0;
    if (item < ORE_FIRST) {
        uint8_t type = image[unit + UNIT_TYPE];
        if (type == CRAB && (image[unit + UNIT_CARGO] == CRAB_HEAVY_CARGO_UNIT || image[unit + UNIT_CARGO + 1] == CRAB_HEAVY_CARGO_UNIT))
            barred = (int16_t)(others | be16(image + TYPE_BARRED_HEX_FLAGS + 2u * SUPER_TANK) | HEX_OCCUPIED);
        else
            barred = (int16_t)(be16(image + TYPE_BARRED_HEX_FLAGS + 2u * type) | others | HEX_OCCUPIED);
    }
    if (!hex_in_list(image, col, row, TURRET_RING_HEXES))
        return item;
    int32_t hex = (int32_t)col * BOARD_ROWS + row;
    uint32_t unit_cell = be32(image + UNIT_MAP_PTR) + (uint32_t)hex;
    if (item >= ORE_FIRST) {
        if (hex_flags_clear(image, col, row, (int16_t)(others | be16(image + ORE_BLOCKING_FLAGS) | HEX_OCCUPIED))) {
            image[unit_cell] = (uint8_t)item;
            apply_tide_to_board(image);
            return 0;
        }
        return load_into_occupant(image, item, image[unit_cell], player, load_ore_into);
    }
    uint16_t occupant = image[unit_cell];
    if (occupant)
        return load_into_occupant(image, item, occupant, player, load_unit_into);
    if (!hex_flags_clear(image, col, row, barred))
        return item;
    if (image[unit + UNIT_TYPE] == PONTOON)
        return stand_at(image, be32(image + PONTOON_MAP_PTR) + (uint32_t)hex, unit, item, col, row);
    if (image[unit + UNIT_TYPE] == BARGE) {
        int16_t facing = image[unit + UNIT_FACING];
        if (!(uint16_t)hex_step_on_board(image, col, row, facing))
            return item;
        int16_t col2 = col, row2 = row;
        hex_neighbour(image, &col2, &row2, facing);
        if (!hex_flags_clear(image, col2, row2, barred))
            return item;
        image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col2 * BOARD_ROWS + row2)] = (uint8_t)item;
        image[unit + UNIT_COL2] = (uint8_t)col2;
        image[unit + UNIT_ROW2] = (uint8_t)row2;
    }
    return stand_at(image, unit_cell, unit, item, col, row);
}

/* $19E08: `ore` loaded into `transporter` (a record), unless it is stuck (a turret takes it even so): into the
 * astronef's hold for a turret or an astronef (ORE_ABOARD of its slot, sfx_01 on a human's turn), the first free of
 * a crab's two slots or a barge's four (after compacting), a layer's empty slot. 0 when loaded, else `ore` back. */
int16_t load_ore_into(uint8_t *image, int16_t ore, uint32_t transporter)
{
    uint8_t type = image[transporter + UNIT_TYPE];
    if ((image[transporter + UNIT_FLAGS] & FLAG_STUCK) && type != TURRET)
        return ore;
    int16_t slot;
    switch (type) {
    case TURRET:
    case ASTRONEF: {
        uint32_t aboard = ORE_ABOARD + 2u * image[transporter + UNIT_SLOT];
        wr16(image + aboard, (uint16_t)(be16(image + aboard) + 1));
        if (!be16(image + (PLAYER_KIND + (uint32_t)((int32_t)(int16_t)be16(image + CURRENT_PLAYER) * 2))))
            sfx_01(image);
        return 0;
    }
    case CRAB:
    case BARGE:
        compact_cargo(image + transporter);
        slot = first_free_cargo_slot(image + transporter);
        if (slot < 0 || (type == CRAB && slot >= CRAB_SLOTS))
            return ore;
        image[transporter + UNIT_CARGO + (uint32_t)(int32_t)slot] = (uint8_t)ore;
        return 0;
    case LAYER:
        if (image[transporter + UNIT_CARGO])
            return ore;
        image[transporter + UNIT_CARGO] = (uint8_t)ore;
        return 0;
    }
    return ore;
}

/* the transporter's unit number, as the original works it out: its record's offset over 16 (ldiv_signed) */
static int16_t transporter_number(uint8_t *image, uint32_t transporter)
{
    return (int16_t)ldiv_signed(image, transporter - be32(image + UNIT_TABLE_PTR), 1u << UNIT_RECORD_SHIFT);
}

/* a unit put aboard `transporter`: carried by it, stuck and carried, facing gone */
static void board_transporter(uint8_t *image, uint32_t unit, uint32_t transporter)
{
    wr16(image + unit + UNIT_TRANSPORTER, (uint16_t)transporter_number(image, transporter));
    image[unit + UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
    image[unit + UNIT_FACING] = FACING_GONE;
}

static int is_tank_class(uint8_t type)
{
    return type == TANK || type == SUPER_TANK || type == PONTOON;
}

/* a crab or a layer driven into a barge: it takes barge_slots_for's slots from `slot` (two with its own number),
 * and its cargo moves after them into the barge, each unit re-carried by the barge; 0, or `unit_no` back when the
 * barge has no room */
static int16_t load_into_barge(uint8_t *image, int16_t unit_no, uint32_t unit, uint32_t barge, int16_t slot)
{
    compact_cargo(image + unit);
    if (slot + barge_slots_for(image, unit) > CARGO_SLOTS)
        return unit_no;
    image[barge + UNIT_CARGO + (uint32_t)(int32_t)slot++] = (uint8_t)unit_no;
    image[barge + UNIT_CARGO + (uint32_t)(int32_t)slot++] = (uint8_t)unit_no;
    image[unit + UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
    image[unit + UNIT_FACING] = FACING_GONE;
    for (int16_t cargo_slot = 0; cargo_slot < CARGO_SLOTS; cargo_slot++) {
        uint8_t item = image[unit + UNIT_CARGO + (uint32_t)cargo_slot];
        if (!item)
            continue;
        if (item < ORE_FIRST)
            board_transporter(image, unit_record(image, item), barge);
        image[unit + UNIT_CARGO + (uint32_t)cargo_slot] = 0;
        image[barge + UNIT_CARGO + (uint32_t)(int32_t)slot++] = item;
    }
    return 0;
}

/* $19F04: `unit_no` loaded into `transporter` (a record), unless that is stuck (a turret takes it even so): built
 * into the astronef's hold for a turret or an astronef (build_unit at the end of the slot's list); into the first
 * free of a crab's two slots for a tank, super tank or pontoon (stuck and carried, its facing kept); into a barge's
 * first free slot for those too, or with its cargo for a crab or a layer. 0 when loaded, else `unit_no` back. */
int16_t load_unit_into(uint8_t *image, int16_t unit_no, uint32_t transporter)
{
    uint8_t kind = image[transporter + UNIT_TYPE];
    if ((image[transporter + UNIT_FLAGS] & FLAG_STUCK) && kind != TURRET)
        return unit_no;
    uint32_t unit = unit_record(image, unit_no);
    int16_t slot;
    switch (kind) {
    case TURRET:
    case ASTRONEF: {
        uint8_t owner_slot = image[transporter + UNIT_SLOT];
        uint32_t list = be32(image + PLAYER_UNIT_LISTS + 4u * owner_slot);
        build_unit(image, list, unit_no, str_length((const char *)(image + list)), owner_slot);
        return 0;
    }
    case CRAB:
        compact_cargo(image + transporter);
        slot = first_free_cargo_slot(image + transporter);
        if (!is_tank_class(image[unit + UNIT_TYPE]) || slot < 0 || slot >= CRAB_SLOTS)
            return unit_no;
        image[transporter + UNIT_CARGO + (uint32_t)(int32_t)slot] = (uint8_t)unit_no;
        wr16(image + unit + UNIT_TRANSPORTER, (uint16_t)transporter_number(image, transporter));
        image[unit + UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
        return 0;
    case BARGE:
        compact_cargo(image + transporter);
        slot = first_free_cargo_slot(image + transporter);
        if (slot < 0)
            return unit_no;
        if (is_tank_class(image[unit + UNIT_TYPE])) {
            image[transporter + UNIT_CARGO + (uint32_t)(int32_t)slot] = (uint8_t)unit_no;
            board_transporter(image, unit, transporter);
            return 0;
        }
        if (image[unit + UNIT_TYPE] == CRAB || image[unit + UNIT_TYPE] == LAYER)
            return load_into_barge(image, unit_no, unit, transporter, slot);
        return unit_no;
    }
    return unit_no;
}

/* $13CE8: the selected unit's action finished (end_unit_action), the selection dropped, `mode` set */
void deselect_unit(uint8_t *image, int16_t mode)
{
    end_unit_action(image);
    wr16(image + SELECTED_UNIT, 0);
    set_action_mode(image, mode);
}

static void spend_one_action_point(uint8_t *image)
{
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - 1));
}

/* a click on cargo slot `slot` of `unit_no`: the carried item put in if the slot is empty (a unit carried, stuck and
 * facing gone; a point spent unless it came out of this unit, a pontoon also lifted off the board), with sfx_04_b;
 * or, carrying nothing, the slot's item taken out (a unit freed) from this unit. The carried item, 0 once put in. */
static int16_t cargo_slot_click(uint8_t *image, int16_t unit_no, int16_t slot, int16_t carried)
{
    uint32_t unit = unit_record(image, unit_no), cell = unit + UNIT_CARGO + (uint32_t)(int32_t)slot;
    if (!carried) {
        if (!image[cell])
            return carried;
        carried = image[cell];
        image[cell] = 0;
        if (carried < ORE_FIRST) {
            uint32_t item = unit_record(image, carried);
            wr16(image + item + UNIT_TRANSPORTER, 0);
            image[item + UNIT_FLAGS] = FLAG_FREE;
        }
        wr16(image + CARRIED_FROM, (uint16_t)unit_no);
        return carried;
    }
    if (image[cell])
        return carried;
    image[cell] = (uint8_t)carried;
    int from_elsewhere = (int16_t)be16(image + CARRIED_FROM) != unit_no;
    if (carried < ORE_FIRST) {
        uint32_t item = unit_record(image, carried);
        wr16(image + item + UNIT_TRANSPORTER, (uint16_t)unit_no);
        image[item + UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
        image[item + UNIT_FACING] = FACING_GONE;
        if (from_elsewhere && image[item + UNIT_TYPE] == PONTOON)
            remove_item_at(image, item);
    }
    if (from_elsewhere)
        spend_one_action_point(image);
    sfx_04_b(image);
    return 0;
}

/* how a transporter's panel and board clicks differ by type (handle_crab_click, handle_layer_click) */
struct click_rules {
    int16_t slot_buttons;                                       /* panel buttons 0..slot_buttons-1 are slot clicks */
    int16_t (*slot_click)(uint8_t *image, int16_t unit_no, int16_t slot, int16_t carried);
    int16_t (*own_hex_slot)(uint8_t *image, uint32_t unit);    /* a click on its own hex: that slot's click, or -1 */
    void (*put_down)(uint8_t *image, int16_t col, int16_t row, int16_t item);   /* an item from a unit put down */
};

/* carrying nothing, the item at (col, row) taken (take_from_hex) and its hex noted; CARRIED_FROM 0 (off the board) */
static int16_t take_item_at(uint8_t *image, int16_t unit_no, int16_t col, int16_t row)
{
    int16_t carried = take_from_hex(image, col, row, unit_no, (int16_t)be16(image + CURRENT_PLAYER));
    if (carried) {
        wr16(image + CARRIED_COL, (uint16_t)col);
        wr16(image + CARRIED_ROW, (uint16_t)row);
    }
    wr16(image + CARRIED_FROM, 0);
    return carried;
}

/* a board click at (x, y) for `unit_no` (a transporter) carrying `carried`: carrying nothing, the item there taken
 * (take_from_hex, its hex noted); else a click on its own hex may be a slot's click; else the item put down
 * (place_item_at) -- anywhere, with the rules' put_down, when it came out of a unit, or only back where it was taken
 * (sfx_04) from the board. The carried item after. */
static int16_t board_click(uint8_t *image, int16_t unit_no, int16_t carried, int16_t x, int16_t y, const struct click_rules *rules)
{
    uint32_t unit = unit_record(image, unit_no);
    int16_t col, row;
    hex_at_screen(image, x, y, (int16_t)be16(image + VIEW_COL), &col, &row);
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER), slot;
    if (!carried) {
        carried = take_item_at(image, unit_no, col, row);
    } else if ((int8_t)image[unit + UNIT_COL] == col && (int8_t)image[unit + UNIT_ROW] == row
               && (slot = rules->own_hex_slot(image, unit)) >= 0) {
        carried = rules->slot_click(image, unit_no, slot, carried);
    } else if (be16(image + CARRIED_FROM)) {
        int16_t item = carried;
        carried = place_item_at(image, col, row, carried, unit_no, player);
        if (!carried)
            rules->put_down(image, col, row, item);
    } else if (col == (int16_t)be16(image + CARRIED_COL) && row == (int16_t)be16(image + CARRIED_ROW)) {
        carried = place_item_at(image, col, row, carried, unit_no, player);
        if (!carried)
            sfx_04(image);
    }
    return carried;
}

/* a click at (x, y) while `*unit_ref` (a transporter) is selected with `*carried_ref` in hand, both updated. On its
 * panel (when shown): the slot buttons, the panel dragged, or closed (carrying nothing: no unit, mode 0); else a
 * board click. */
static void transporter_click(uint8_t *image, uint32_t unit_ref, uint32_t carried_ref, uint32_t panel_x, uint32_t panel_y,
                              int16_t x, int16_t y, const struct click_rules *rules)
{
    int16_t unit_no = (int16_t)be16(image + unit_ref), carried = (int16_t)be16(image + carried_ref);
    int16_t button = find_rect_at(image, x, y, be32(image + UNIT_PANEL_RECTS_PTR));
    if (button >= 0 && be16(image + STATUS_PANEL_SHOWN)) {
        if (button < rules->slot_buttons)
            carried = rules->slot_click(image, unit_no, button, carried);
        else if (button == UNIT_BUTTON_DRAG)
            drag_unit_panel(image, unit_no, panel_x, panel_y, x, y, 0);
        else if (button == UNIT_BUTTON_CLOSE && !carried) {
            unit_no = 0;
            set_action_mode(image, 0);
        }
    } else {
        carried = board_click(image, unit_no, carried, x, y, rules);
    }
    wr16(image + unit_ref, (uint16_t)unit_no);
    wr16(image + carried_ref, (uint16_t)carried);
}

/* a crab: its free slot when among its first two */
static int16_t crab_own_hex_slot(uint8_t *image, uint32_t unit)
{
    int16_t slot = first_free_cargo_slot(image + unit);
    return slot >= 0 && slot < CRAB_SLOTS ? slot : -1;
}

/* a crab's item from a unit put down: a point spent, the step sound */
static void crab_put_down(uint8_t *image, int16_t col, int16_t row, int16_t item)
{
    spend_one_action_point(image);
    play_move_sound(image, col, row, item);
}

/* $196EE: a click while a crab is selected (transporter_click): cargo slots 0-1 */
void handle_crab_click(uint8_t *image, uint32_t unit_ref, uint32_t carried_ref, uint32_t panel_x, uint32_t panel_y,
                       int16_t x, int16_t y)
{
    static const struct click_rules crab = { CRAB_SLOTS, cargo_slot_click, crab_own_hex_slot, crab_put_down };
    transporter_click(image, unit_ref, carried_ref, panel_x, panel_y, x, y, &crab);
}

/* a layer panel click on its one slot (`button` 0-3: ore, a tank, a pontoon, a crab): the carried item put in if the
 * slot is empty -- turned into ore, a unit destroyed, a point spent for ore from elsewhere -- with sfx_04_b; or,
 * carrying nothing and the slot full, its ore taken out as ore or built into a unit from the reserve (when the
 * reserve has one), from this unit. The carried item, 0 once put in. */
static int16_t layer_slot_click(uint8_t *image, int16_t unit_no, int16_t button, int16_t carried)
{
    uint32_t unit = unit_record(image, unit_no);
    if (carried) {
        if (image[unit + UNIT_CARGO])
            return carried;
        if (carried < ORE_FIRST)
            destroy_unit(image, carried);
        else if ((int16_t)be16(image + CARRIED_FROM) != unit_no)
            spend_one_action_point(image);
        image[unit + UNIT_CARGO] = ORE_FIRST;
        sfx_04_b(image);
        return 0;
    }
    if (!image[unit + UNIT_CARGO])
        return carried;
    uint32_t in_reserve = 0;
    int16_t type = 0;
    switch (button) {
    case LAYER_BUTTON_ORE:
        break;
    case LAYER_BUTTON_TANK:
        in_reserve = RESERVE_HAS_TANK, type = TANK;
        break;
    case LAYER_BUTTON_PONTOON:
        in_reserve = RESERVE_HAS_PONTOON, type = PONTOON;
        break;
    case LAYER_BUTTON_CRAB:
        in_reserve = RESERVE_HAS_CRAB, type = CRAB;
        break;
    }
    if (!type)
        carried = ORE_FIRST;
    else if (be16(image + in_reserve))
        carried = take_unit_from_reserve(image, type, unit);
    else
        return carried;
    image[unit + UNIT_CARGO] = 0;
    wr16(image + CARRIED_FROM, (uint16_t)unit_no);
    return carried;
}

/* a layer: its own hex is its slot (button 0's click) when that is free */
static int16_t layer_own_hex_slot(uint8_t *image, uint32_t unit)
{
    return first_free_cargo_slot(image + unit) == 0 ? LAYER_BUTTON_ORE : -1;
}

/* a layer's item from a unit put down: sfx_10 for a unit, sfx_04 for ore, then a point spent */
static void layer_put_down(uint8_t *image, int16_t col, int16_t row, int16_t item)
{
    (void)col, (void)row;
    if (item < ORE_FIRST)
        sfx_10(image);
    else
        sfx_04(image);
    spend_one_action_point(image);
}

/* $1A304: a click while a layer is selected (transporter_click): its one slot by panel buttons 0-3 */
void handle_layer_click(uint8_t *image, uint32_t unit_ref, uint32_t carried_ref, uint32_t panel_x, uint32_t panel_y,
                        int16_t x, int16_t y)
{
    static const struct click_rules layer = { LAYER_SLOT_BUTTONS, layer_slot_click, layer_own_hex_slot, layer_put_down };
    transporter_click(image, unit_ref, carried_ref, panel_x, panel_y, x, y, &layer);
}

/* a barge slot click (`slot` 0-3). Carrying an item: it is loaded into the barge (load_unit_into / load_ore_into);
 * if it came from elsewhere and went in, a point is spent with sfx_04_b (after sfx_none for ore, a pontoon lifted
 * off the board). `locked`, the slot's item is loaded into the carried unit instead (none for ore in hand).
 * Carrying nothing (and not locked): the slot's item taken out from this unit, a unit freed -- a crab or layer also
 * clearing the slot after the one cargo_slot_of finds it in, and that slot cleared instead of `slot`. The carried
 * item after. */
static int16_t barge_slot_click_at(uint8_t *image, int16_t unit_no, int16_t slot, int16_t carried, int16_t locked)
{
    uint32_t unit = unit_record(image, unit_no), cell = unit + UNIT_CARGO + (uint32_t)(int32_t)slot;
    if (carried) {
        int16_t item = carried;
        if (locked) {
            if (item >= ORE_FIRST || !image[cell])
                return carried;
            uint32_t into = unit_record(image, item);
            int16_t aboard = image[cell];
            if (!(aboard < ORE_FIRST ? load_unit_into(image, aboard, into) : load_ore_into(image, aboard, into)))
                image[cell] = 0;
            return carried;
        }
        carried = item < ORE_FIRST ? load_unit_into(image, item, unit) : load_ore_into(image, item, unit);
        if ((int16_t)be16(image + CARRIED_FROM) != unit_no && !carried) {
            if (item >= ORE_FIRST)
                sfx_none(image);
            else if (image[unit_record(image, item) + UNIT_TYPE] == PONTOON)
                remove_item_at(image, unit_record(image, item));
            sfx_04_b(image);
            spend_one_action_point(image);
        }
        return carried;
    }
    if (locked || !image[cell])
        return carried;
    carried = image[cell];
    if (carried < ORE_FIRST) {
        uint32_t item = unit_record(image, carried);
        wr16(image + item + UNIT_TRANSPORTER, 0);
        image[item + UNIT_FLAGS] = FLAG_FREE;
        if (image[item + UNIT_TYPE] == CRAB || image[item + UNIT_TYPE] == LAYER) {
            slot = cargo_slot_of(image, unit, carried);
            image[unit + UNIT_CARGO + (uint32_t)(int32_t)(int16_t)(slot + 1)] = 0;
        }
    }
    image[unit + UNIT_CARGO + (uint32_t)(int32_t)slot] = 0;
    wr16(image + CARRIED_FROM, (uint16_t)unit_no);
    return carried;
}

/* board clicks reach a barge's slots only unlocked */
static int16_t barge_slot_click(uint8_t *image, int16_t unit_no, int16_t slot, int16_t carried)
{
    return barge_slot_click_at(image, unit_no, slot, carried, 0);
}

/* a barge: its own hex is its first free slot's click */
static int16_t barge_own_hex_slot(uint8_t *image, uint32_t unit)
{
    return first_free_cargo_slot(image + unit);
}

/* $1A848: a click while a barge is selected, its cargo compacted first: its four slots by panel buttons 0-3, the
 * panel dragged, or closed (carrying nothing: no unit, CARRIED_FROM cleared, mode 0); else, unless `locked`, a board
 * click (board_click, its put-down effect the crab's) */
void handle_barge_click(uint8_t *image, uint32_t unit_ref, uint32_t carried_ref, uint32_t panel_x, uint32_t panel_y,
                        int16_t x, int16_t y, int16_t locked)
{
    static const struct click_rules barge = { CARGO_SLOTS, barge_slot_click, barge_own_hex_slot, crab_put_down };
    int16_t unit_no = (int16_t)be16(image + unit_ref), carried = (int16_t)be16(image + carried_ref);
    compact_cargo(image + unit_record(image, unit_no));
    int16_t button = find_rect_at(image, x, y, be32(image + UNIT_PANEL_RECTS_PTR));
    if (button >= 0 && be16(image + STATUS_PANEL_SHOWN)) {
        if (button < CARGO_SLOTS)
            carried = barge_slot_click_at(image, unit_no, button, carried, locked);
        else if (button == UNIT_BUTTON_DRAG)
            drag_unit_panel(image, unit_no, panel_x, panel_y, x, y, 0);
        else if (button == UNIT_BUTTON_CLOSE && !carried) {
            unit_no = 0;
            wr16(image + CARRIED_FROM, 0);
            set_action_mode(image, 0);
        }
    } else if (!locked) {
        carried = board_click(image, unit_no, carried, x, y, &barge);
    }
    wr16(image + unit_ref, (uint16_t)unit_no);
    wr16(image + carried_ref, (uint16_t)carried);
}

/* an astronef hold click at list entry `entry` (a panel button 0-3 past the list's scroll, or the list's end).
 * Carrying an item: it is loaded into the astronef (load_unit_into: built into the hold / load_ore_into); if it came
 * from elsewhere and went in, a point is spent -- sfx_01 for ore, else sfx_04_b and a pontoon lifted off the board.
 * `locked`, the entry's unit is loaded into the carried unit instead (none for ore in hand), and leaves the list.
 * Carrying nothing (and not locked): the entry taken out of the hold list, a unit freed, from this unit. The carried
 * item after. */
static int16_t hold_click(uint8_t *image, int16_t unit_no, int16_t entry, int16_t carried, int16_t locked)
{
    uint32_t astronef = unit_record(image, unit_no);
    uint8_t slot = image[astronef + UNIT_SLOT];
    uint32_t list = be32(image + PLAYER_UNIT_LISTS + 4u * slot), cell = list + (uint32_t)(int32_t)entry;
    uint32_t count = PLAYER_HOLD_COUNTS + 2u * slot;
    if (carried) {
        int16_t item = carried;
        if (locked) {
            if (item >= ORE_FIRST || !image[cell])
                return carried;
            if (!load_unit_into(image, image[cell], unit_record(image, item))) {
                image[cell] = 0;
                wr16(image + count, (uint16_t)(be16(image + count) - 1));
            }
            return carried;
        }
        carried = item < ORE_FIRST ? load_unit_into(image, item, astronef) : load_ore_into(image, item, astronef);
        if ((int16_t)be16(image + CARRIED_FROM) != unit_no && !carried) {
            if (item >= ORE_FIRST) {
                sfx_01(image);
            } else {
                sfx_04_b(image);
                if (image[unit_record(image, item) + UNIT_TYPE] == PONTOON)
                    remove_item_at(image, unit_record(image, item));
            }
            spend_one_action_point(image);
        }
        return carried;
    }
    if (locked || !image[cell])
        return carried;
    carried = image[cell];
    if (carried < ORE_FIRST) {
        uint32_t item = unit_record(image, carried);
        wr16(image + item + UNIT_TRANSPORTER, 0);
        image[item + UNIT_FLAGS] = FLAG_FREE;
    }
    image[cell] = 0;
    wr16(image + count, (uint16_t)(be16(image + count) - 1));
    wr16(image + CARRIED_FROM, (uint16_t)unit_no);
    return carried;
}

/* the astronef or one of its slot's three turrets stands on (col, row) */
static int on_astronef(uint8_t *image, uint32_t astronef, int16_t col, int16_t row)
{
    if ((int8_t)image[astronef + UNIT_COL] == col && (int8_t)image[astronef + UNIT_ROW] == row)
        return 1;
    uint32_t turrets = PLAYER_TURRETS + (uint32_t)image[astronef + UNIT_SLOT] * TURRETS_PER_ASTRONEF * 2u;
    for (int16_t turret = 0; turret < TURRETS_PER_ASTRONEF; turret++) {
        uint32_t unit = unit_record(image, (int16_t)be16(image + turrets + 2u * (uint32_t)turret));
        if ((int8_t)image[unit + UNIT_COL] == col && (int8_t)image[unit + UNIT_ROW] == row)
            return 1;
    }
    return 0;
}

/* $1AB62: a click while an astronef is selected, `*scroll_ref` its hold list's scroll. On its panel (when shown; the
 * forced scroll flags turn any click into buttons 5 / 6): list entries by buttons 0-3 past the scroll (hold_click),
 * the scroll down / up (to 0 .. HOLD_LIST_LAST), the panel dragged (with the scroll), closed (carrying nothing: no
 * unit, CARRIED_FROM cleared, mode 0), or GAME_SETTING_A's low bit toggled (9). Off the panel, `locked`: the carried
 * barge rotated. Else on the board: carrying nothing, the item there taken (its hex and facing noted); a click on the
 * astronef or its turrets puts the item at the hold list's end (the scroll set there); else the item put down
 * (place_item_at) -- anywhere, a point spent with the step sound, when it came out of a unit, or only back where it
 * was taken from the board (sfx_04), a barge only if still facing as it was taken. */
void handle_astronef_click(uint8_t *image, uint32_t unit_ref, uint32_t carried_ref, uint32_t scroll_ref, uint32_t panel_x,
                           uint32_t panel_y, int16_t x, int16_t y, int16_t locked)
{
    int16_t unit_no = (int16_t)be16(image + unit_ref), carried = (int16_t)be16(image + carried_ref);
    uint32_t astronef = unit_record(image, unit_no);
    uint32_t list = be32(image + PLAYER_UNIT_LISTS + 4u * image[astronef + UNIT_SLOT]);
    int16_t button = find_rect_at(image, x, y, be32(image + UNIT_PANEL_RECTS_PTR));
    if (be16(image + LIST_FORCE_SCROLL_DOWN))
        button = UNIT_BUTTON_SCROLL_DOWN;
    else if (be16(image + LIST_FORCE_SCROLL_UP))
        button = UNIT_BUTTON_SCROLL_UP;
    int16_t scroll = (int16_t)be16(image + scroll_ref);
    if (button >= 0 && be16(image + STATUS_PANEL_SHOWN)) {
        if (button < HOLD_SLOT_BUTTONS)
            carried = hold_click(image, unit_no, (int16_t)(button + scroll), carried, locked);
        else if (button == UNIT_BUTTON_SCROLL_DOWN && scroll > 0)
            wr16(image + scroll_ref, (uint16_t)(scroll - 1));
        else if (button == UNIT_BUTTON_SCROLL_UP && scroll < HOLD_LIST_LAST)
            wr16(image + scroll_ref, (uint16_t)(scroll + 1));
        else if (button == UNIT_BUTTON_DRAG)
            drag_unit_panel(image, unit_no, panel_x, panel_y, x, y, scroll);
        else if (button == UNIT_BUTTON_CLOSE && !carried) {
            unit_no = 0;
            wr16(image + CARRIED_FROM, 0);
            set_action_mode(image, 0);
        } else if (button == UNIT_BUTTON_TOGGLE)
            image[GAME_SETTING_A + 1] ^= 1;
    } else if (locked) {
        rotate_barge(image, carried);
    } else {
        int16_t col, row;
        hex_at_screen(image, x, y, (int16_t)be16(image + VIEW_COL), &col, &row);
        int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
        if (!carried) {
            carried = take_item_at(image, unit_no, col, row);
            if (carried)
                wr16(image + CARRIED_FACING, image[unit_record(image, carried) + UNIT_FACING]);
        } else if (on_astronef(image, astronef, col, row)) {
            int16_t end = str_length((const char *)(image + list));
            wr16(image + scroll_ref, (uint16_t)end);
            carried = hold_click(image, unit_no, end, carried, locked);
        } else if (be16(image + CARRIED_FROM)) {
            int16_t item = carried;
            carried = place_item_at(image, col, row, carried, unit_no, player);
            if (!carried)
                crab_put_down(image, col, row, item);
        } else if (col == (int16_t)be16(image + CARRIED_COL) && row == (int16_t)be16(image + CARRIED_ROW)) {
            int turned = carried >= BARGE_FIRST && carried < BARGE_END
                         && image[unit_record(image, carried) + UNIT_FACING] != be16(image + CARRIED_FACING);
            if (!turned)
                carried = place_item_at(image, col, row, carried, unit_no, player);
            if (!carried)
                sfx_04(image);
        }
    }
    wr16(image + unit_ref, (uint16_t)unit_no);
    wr16(image + carried_ref, (uint16_t)carried);
}

/* astronef_take_off's busy-wait on SAMPLE_PLAYING after sfx_12_short_b: the original's re-read of it */
#define TAKE_OFF_SAMPLE_WAIT_PC 0x13dfcu

/* the unit's hex on the unit map emptied (the original's col * 24 through lmul32, the col signed) */
static void clear_unit_hex(uint8_t *image, uint32_t unit)
{
    image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)(int8_t)image[unit + UNIT_COL] * BOARD_ROWS + (int8_t)image[unit + UNIT_ROW])] = 0;
}

/* a unit off the board: no owner, its hex emptied */
static void lift_off(uint8_t *image, uint32_t unit)
{
    image[unit + UNIT_OWNER] = 0;
    clear_unit_hex(image, unit);
}

/* $13D04: `astronef` (a record) takes off: its owner noted for its slot (ASTRONEF_OWNER_AT_TURN_START), the owner's
 * tallies gaining the hold's ore and its units (the hold list's, the turrets left and the astronef itself); the
 * astronef and its slot's three turrets leave the board, the tide redone; the take-off sounds (the first waited out), then the last turret's
 * landing marker animated along TAKE_OFF_PATH_XS / _YS from its hex. The marker's orientation is the original's d6, which it
 * never sets: its caller's (include/regs.h). */
void astronef_take_off(uint8_t *image, uint32_t astronef)
{
    uint8_t slot = image[astronef + UNIT_SLOT], owner = image[astronef + UNIT_OWNER];
    wr16(image + (ASTRONEF_OWNER_AT_TURN_START + 2u * slot), owner);
    uint32_t ore = PLAYER_ORE_ABOARD + 2u * owner, units = PLAYER_UNITS_ABOARD + 2u * owner;
    wr16(image + ore, (uint16_t)(be16(image + ore) + be16(image + (ORE_ABOARD + 2u * slot))));
    int16_t listed = count_unit_list(image + be32(image + (PLAYER_UNIT_LISTS + 4u * slot)));
    /* the original pushes the record's long address where count_turrets_left takes a word player: it reads the
     * address's high word */
    int16_t turrets = count_turrets_left(image, (int16_t)(astronef >> 16));
    wr16(image + units, (uint16_t)(be16(image + units) + listed + turrets + 1));
    clear_unit_hex(image, astronef);
    image[astronef + UNIT_OWNER] = 0;
    uint32_t turret = astronef;
    for (int16_t n = 0; n < TURRETS_PER_ASTRONEF; n++) {
        turret = unit_record(image, (int16_t)be16(image + (PLAYER_TURRETS + (uint32_t)((int32_t)slot * TURRETS_PER_ASTRONEF * 2 + n * 2))));
        lift_off(image, turret);
    }
    apply_tide_to_board(image);
    sfx_12_short_b(image);
    uint16_t playing;
    do
        if (!sched_poll16(image, SAMPLE_PLAYING, TAKE_OFF_SAMPLE_WAIT_PC, &playing))
            return;
    while (playing);
    sfx_12(image);
    int16_t turret_no = (int16_t)ldiv_signed(image, turret - be32(image + UNIT_TABLE_PTR), 1u << UNIT_RECORD_SHIFT);
    int16_t col = (int8_t)image[turret + UNIT_COL], row = (int8_t)image[turret + UNIT_ROW];
    animate_path(image, hex_screen_x(image, col, row), hex_screen_y(image, col), turret_no, reg_low(fmp_regs.d6), TAKE_OFF_PATH_XS,
                 TAKE_OFF_PATH_YS, 0);
    stop_looping_sample(image);
}

/* $21498: every astronef the current (computer) player owns takes off, in unit order: the view centred on it and
 * the board redrawn first (astronef_take_off clears its owner, so the walk moves on) */
void computer_take_off(uint8_t *image)
{
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += 1u << UNIT_RECORD_SHIFT)
        if (image[unit + UNIT_TYPE] == ASTRONEF && image[unit + UNIT_OWNER] == (uint16_t)be16(image + CURRENT_PLAYER)) {
            center_view_on(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW]);
            redraw_board(image);
            astronef_take_off(image, unit);
        }
}

/* $1995E: `mover` (unit number) takes what is at (col, row), if the hex is in the near ring (NEAR_RING_HEXES)
 * and enterable (hex_flags_clear against the player's blocking bits and the item's type mask; ore uses the
 * tank's): ore; a unit of the player that is not stuck and that the mover may carry (CARRY_TABLE; a barge
 * leaves both its hexes); else, on an empty hex, a pontoon (not for a layer). The item leaves its map, the
 * board's flags are redone, and its number is returned; 0 when nothing was taken. */
int16_t take_from_hex(uint8_t *image, int16_t col, int16_t row, int16_t mover_no, int16_t player)
{
    uint32_t unit_map = be32(image + UNIT_MAP_PTR);
    int32_t hex = (int32_t)col * BOARD_ROWS + row;
    int16_t item = image[unit_map + (uint32_t)hex];
    uint16_t others = be16(image + (OTHER_PLAYERS_BITS + (uint32_t)((int32_t)player * 2)));
    uint32_t record = unit_record(image, item);
    int16_t barred = (int16_t)(item >= ORE_FIRST ? others | be16(image + TYPE_BARRED_HEX_FLAGS + 2u * TANK)
                                                 : be16(image + TYPE_BARRED_HEX_FLAGS + 2u * image[record + UNIT_TYPE]) | others);
    uint32_t mover = unit_record(image, mover_no);
    if (!(uint16_t)hex_in_list(image, col, row, NEAR_RING_HEXES) || !(uint16_t)hex_flags_clear(image, col, row, barred))
        return 0;
    if (item < ORE_FIRST) {
        if (item == 0 || image[record + UNIT_OWNER] != (uint16_t)player || (image[record + UNIT_FLAGS] & FLAG_STUCK)) {
            uint32_t pontoon_at = be32(image + PONTOON_MAP_PTR) + (uint32_t)hex;
            uint8_t pontoon = image[pontoon_at];
            if (!pontoon || item != 0 || image[mover + UNIT_TYPE] == LAYER)
                return 0;
            image[pontoon_at] = 0;
            apply_tide_to_board(image);
            return pontoon;
        }
        uint32_t may = CARRY_TABLE + (uint32_t)image[mover + UNIT_TYPE] * CARRY_TABLE_ROW + image[record + UNIT_TYPE];
        if (!image[may])
            return 0;
        if (image[record + UNIT_TYPE] == BARGE) {
            image[unit_map + (uint32_t)((int32_t)(int8_t)image[record + UNIT_COL] * BOARD_ROWS
                                        + (int8_t)image[record + UNIT_ROW])] = 0;
            image[unit_map + (uint32_t)((int32_t)(int8_t)image[record + UNIT_COL2] * BOARD_ROWS
                                        + (int8_t)image[record + UNIT_ROW2])] = 0;
        }
    }
    image[unit_map + (uint32_t)hex] = 0;
    apply_tide_to_board(image);
    return item;
}

/* the unit map's byte for (col, row): col * 24 + row, the original's lmul32 or muls on signed values */
static uint32_t unit_map_hex(const uint8_t *image, int16_t col, int16_t row)
{
    return be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row);
}

/* $17E00: whatever stands on the unit's hex is destroyed and cleared off the map, then the pontoons left
 * unconnected sink */
void remove_item_at(uint8_t *image, uint32_t unit)
{
    uint32_t hex = unit_map_hex(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW]);
    if (image[hex]) {
        destroy_unit(image, image[hex]);
        image[hex] = 0;
    }
    drop_unconnected_pontoons(image);
}

/* $1A5D4: what is at (col, row) destroyed: ore is cleared off the map; when a pontoon lies there, what stands on
 * the pontoon's hex goes (remove_item_at), the hex is cleared and the reserve recounted; else the unit, with
 * every unit in its hold, and both of a barge's hexes. Then the tide is applied to the board again and the current player's units re-checked. */
void destroy_item_at(uint8_t *image, int16_t col, int16_t row, int16_t item)
{
    uint32_t offset = (uint32_t)((int32_t)col * BOARD_ROWS + row);
    if (item >= ORE_FIRST) {
        image[be32(image + UNIT_MAP_PTR) + offset] = 0;
    } else if (image[be32(image + PONTOON_MAP_PTR) + offset]) {
        uint32_t pontoon_hex = be32(image + PONTOON_MAP_PTR) + offset;
        uint32_t pontoon = be32(image + UNIT_TABLE_PTR) + ((uint32_t)image[pontoon_hex] << UNIT_RECORD_SHIFT);
        image[pontoon_hex] = 0;
        remove_item_at(image, pontoon);
        image[be32(image + UNIT_MAP_PTR) + offset] = 0;
        count_reserve_units(image);
    } else {
        uint32_t unit = unit_record(image, item);
        for (uint32_t slot = 0; slot < CARGO_SLOTS; slot++) {
            uint8_t cargo = image[unit + UNIT_CARGO + slot];
            if (cargo && cargo < ORE_FIRST)
                destroy_unit(image, cargo);
        }
        if (image[unit + UNIT_TYPE] == BARGE) {
            image[unit_map_hex(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW])] = 0;
            image[unit_map_hex(image, (int8_t)image[unit + UNIT_COL2], (int8_t)image[unit + UNIT_ROW2])] = 0;
        }
        image[be32(image + UNIT_MAP_PTR) + offset] = 0;
        destroy_unit(image, item);
    }
    apply_tide_to_board(image);
    update_unit_stuck_flags(image, (int16_t)be16(image + CURRENT_PLAYER));
}
