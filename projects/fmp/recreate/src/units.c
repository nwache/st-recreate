/* units module: cargo slots, unit lists and rect tables, verified against the original by
 * test/test_catalog.py (gen_units.py). Counters are words, as in the original. */
#include "machine.h"
#include "units.h"
#include "players.h"
#include "hex.h"
#include "cargo.h"
#include "misc.h"
#include "scores.h"
#include "sound.h"
#include "regs.h"

/* $17A2C */
int16_t str_length(uint8_t *image, uint32_t text)
{
    int16_t length = 0;
    while (image[text++])
        length++;
    return length;
}

/* $17A50: -1 when all four slots hold something */
int16_t first_free_cargo_slot(uint8_t *image, uint32_t unit)
{
    for (int16_t slot = 0; slot < CARGO_SLOTS; slot++)
        if (!image[unit + UNIT_CARGO + (uint32_t)slot])
            return slot;
    return -1;
}

/* $17A82: bubble passes until no slot moves, so the empty slots end up last */
void compact_cargo(uint8_t *image, uint32_t unit)
{
    uint8_t *cargo = image + unit + UNIT_CARGO;
    int moved;
    do {
        moved = 0;
        for (int slot = 0; slot < CARGO_SLOTS - 1; slot++)
            if (!cargo[slot] && cargo[slot + 1]) {
                cargo[slot] = cargo[slot + 1];
                cargo[slot + 1] = 0;
                moved = 1;
            }
    } while (moved);
}

/* $17BD0: the terminator entry is copied (and offset) before it is recognised */
void translate_rect_table(uint8_t *image, int16_t dx, int16_t dy, uint32_t dst, uint32_t src)
{
    /* x_min, x_max, y_min, y_max, in the original's order (it matters if the tables overlap) */
    static const uint32_t field[] = {2, 4, 6, 8};
    for (;; dst += RECT_TABLE_STRIDE, src += RECT_TABLE_STRIDE) {
        wr16(image + dst, be16(image + src));
        for (int i = 0; i < 4; i++)
            wr16(image + dst + field[i], (uint16_t)(be16(image + src + field[i]) + (i < 2 ? dx : dy)));
        if (be16(image + dst) == RECT_TABLE_END)
            return;
    }
}

/* $17F8C. The original keeps the last occupied index in d5, which it never sets for an EMPTY list: the
 * bubble pass then runs to whatever the caller left in d5 (include/regs.h), past the list. */
void sort_unit_list(uint8_t *image, uint32_t list)
{
    int16_t last = reg_low(fmp_regs.d5);
    for (int16_t i = 0; i < UNIT_LIST_SPAN; i++)
        if (image[list + (uint32_t)i])
            last = i;
    int moved;
    do {
        moved = 0;
        for (int16_t i = 0; i < last; i++)
            if (!image[list + (uint32_t)i] && image[list + (uint32_t)i + 1]) {
                image[list + (uint32_t)i] = image[list + (uint32_t)i + 1];
                image[list + (uint32_t)i + 1] = 0;
                moved = 1;
            }
    } while (moved);
}

/* $17FE2 */
int16_t count_unit_list(uint8_t *image, uint32_t list)
{
    int16_t count = 0;
    for (int16_t i = 0; i < UNIT_LIST_SPAN; i++)
        if (image[list + (uint32_t)i])
            count++;
    return count;
}

/* $17C2E: what a transporter picks up on the hex -- the player's own unit there (never a turret or an
 * astronef: 0), its hex (both for a barge) cleared; else the item on the pontoon map, taken off it. The board
 * flags are reapplied after either. 0 when there is nothing to take. */
int16_t pick_up_at(uint8_t *image, int16_t col, int16_t row, int16_t player)
{
    uint32_t units = be32(image + UNIT_MAP_PTR);
    int32_t hex = (int32_t)col * BOARD_ROWS + row;
    int16_t occupant = image[units + (uint32_t)hex];
    uint32_t unit = be32(image + UNIT_TABLE_PTR) + ((uint32_t)occupant << UNIT_RECORD_SHIFT);
    if (occupant && image[unit + UNIT_OWNER] == (uint16_t)player) {
        if (image[unit + UNIT_TYPE] == TURRET || image[unit + UNIT_TYPE] == ASTRONEF)
            return 0;
        if (image[unit + UNIT_TYPE] == BARGE) {
            image[units + (uint32_t)((int32_t)(int8_t)image[unit + UNIT_COL] * BOARD_ROWS + (int8_t)image[unit + UNIT_ROW])] = 0;
            image[units + (uint32_t)((int32_t)(int8_t)image[unit + UNIT_COL2] * BOARD_ROWS + (int8_t)image[unit + UNIT_ROW2])] = 0;
        } else {
            image[units + (uint32_t)hex] = 0;
        }
        apply_tide_to_board(image);
        return occupant;
    }
    uint32_t pontoon = be32(image + PONTOON_MAP_PTR) + (uint32_t)hex;
    int16_t item = image[pontoon];
    if (!item)
        return 0;
    image[pontoon] = 0;
    apply_tide_to_board(image);
    return item;
}

static int16_t class_at(uint8_t *image, uint32_t map_ptr, int16_t col, int16_t row)
{
    int32_t hex = (int32_t)col * BOARD_ROWS + row;
    return (int16_t)terrain_class(image, image[be32(image + map_ptr) + (uint32_t)hex]);
}

static uint8_t zone_at(const uint8_t *image, int16_t col, int16_t row)
{
    return image[be32(image + LANDING_ZONE_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)];
}

static int is_water_class(int16_t class)
{
    return class == TERRAIN_SEA || class == TERRAIN_REEF;
}

/* $17AEE: a sea or reef hex of the normal-tide map with a neighbour that is neither and lies in the
 * player's landing zone */
uint32_t check_coast_hex(uint8_t *image, int16_t col, int16_t row, int16_t player)
{
    if (!is_water_class(class_at(image, MAP_NORMAL_PTR, col, row)))
        return 0;
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(image, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(image, &next_col, &next_row, dir);
        if (!is_water_class(class_at(image, MAP_NORMAL_PTR, next_col, next_row))
            && zone_at(image, next_col, next_row) == (uint16_t)player)
            return 1;
    }
    return 0;
}

/* $18142: a neighbour whose terrain at the current tide gives the hex_flags HEX_FLAGS_LAND or
 * HEX_MOUNTAIN (a mountain) */
uint32_t hex_touches_land(uint8_t *image, int16_t col, int16_t row)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(image, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(image, &next_col, &next_row, dir);
        int16_t class = class_at(image, MAP_CURRENT_PTR, next_col, next_row);
        int32_t at = (int32_t)(int16_t)be16(image + TIDE) * TIDE_ROW_BYTES + (int32_t)class * 2;
        int16_t flags = (int16_t)be16(image + (TIDE_TERRAIN_FLAGS + (uint32_t)at));
        if (flags == HEX_FLAGS_LAND || flags == HEX_MOUNTAIN)
            return 1;
    }
    return 0;
}

/* $181E6: a neighbour in the player's landing zone */
uint32_t hex_touches_zone(uint8_t *image, int16_t col, int16_t row, int16_t player)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(image, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(image, &next_col, &next_row, dir);
        if (zone_at(image, next_col, next_row) == (uint16_t)player)
            return 1;
    }
    return 0;
}

/* $1825E: zone_overlay_map = 1 on the hexes bordering the player's landing zone, 0 elsewhere (the zone
 * itself included) */
void clear_zone_overlay(uint8_t *image, int16_t player)
{
    uint32_t overlay = be32(image + ZONE_OVERLAY_MAP_PTR);
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++, overlay++)
            image[overlay] = zone_at(image, col, row) != (uint16_t)player
                             && (uint16_t)hex_touches_zone(image, col, row, player);
}

/* $182D6: zone_overlay_map = 1 on every zone hex with an on-board neighbour outside its zone (the zone's
 * edge), 0 elsewhere */
void build_zone_overlay(uint8_t *image)
{
    uint32_t overlay = be32(image + ZONE_OVERLAY_MAP_PTR);
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++, overlay++) {
            uint8_t zone = zone_at(image, col, row);
            image[overlay] = 0;
            if (!zone)
                continue;
            for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
                if (!(uint16_t)hex_step_on_board(image, col, row, dir))
                    continue;
                int16_t next_col = col, next_row = row;
                hex_neighbour(image, &next_col, &next_row, dir);
                if (zone_at(image, next_col, next_row) != zone) {
                    image[overlay] = 1;
                    break;
                }
            }
        }
}

static uint32_t board_index(int16_t col, int16_t row)
{
    return (uint32_t)((int32_t)col * BOARD_ROWS + row);
}

/* $180A0: a chain of pontoons from a neighbour of (col, row) reaches a hex next to land (hex_touches_land).
 * Recursive: each pontoon is lifted off pontoon_map while its own neighbours are searched, and put back. */
uint32_t adjacent_pontoon(uint8_t *image, int16_t col, int16_t row)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(image, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(image, &next_col, &next_row, dir);
        uint32_t at = be32(image + PONTOON_MAP_PTR) + board_index(next_col, next_row);
        uint8_t pontoon = image[at];
        if (!pontoon)
            continue;
        if ((uint16_t)hex_touches_land(image, next_col, next_row))
            return 1;
        image[at] = 0;
        uint32_t found = (uint16_t)adjacent_pontoon(image, next_col, next_row);
        image[at] = pontoon;
        if (found)
            return 1;
    }
    return 0;
}

/* $18010: the pontoon rule -- a pontoon with no land neighbour and no chain to one is destroyed with the unit on
 * its hex; the scan starts over from the first hex after each loss, until none is lost */
void drop_unconnected_pontoons(uint8_t *image)
{
restart:
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++) {
            uint32_t at = be32(image + PONTOON_MAP_PTR) + board_index(col, row);
            uint8_t pontoon = image[at];
            if (!pontoon || (uint16_t)hex_touches_land(image, col, row))
                continue;
            image[at] = 0;
            if ((uint16_t)adjacent_pontoon(image, col, row)) {
                image[at] = pontoon;
                continue;
            }
            destroy_unit(image, pontoon);
            uint32_t unit_at = be32(image + UNIT_MAP_PTR) + board_index(col, row);
            uint8_t occupant = image[unit_at];
            if (occupant) {
                image[unit_at] = 0;
                destroy_unit(image, occupant);
            }
            image[at] = 0;
            goto restart;
        }
}

/* $17D2A: `unit_no` set down at (col, row) if the hex is free -- on the unit map, or for a pontoon on the pontoon
 * map, unless a boat, barge, turret or astronef stands there -- with the step sound (sfx_00 when the hex now
 * holds it, else sfx_04); a pontoon redoes the board's tide. 1 when it was set down. */
int16_t can_drop_at(uint8_t *image, int16_t col, int16_t row, int16_t unit_no)
{
    uint32_t unit = unit_record(image, unit_no);
    int32_t hex = (int32_t)col * BOARD_ROWS + row;
    uint32_t cell = be32(image + UNIT_MAP_PTR) + (uint32_t)hex;
    if (image[unit + UNIT_TYPE] == PONTOON) {
        uint16_t occupant = image[cell];
        if (occupant && occupant < ORE_FIRST) {
            uint8_t type = image[unit_record(image, (int16_t)occupant) + UNIT_TYPE];
            if (type == BARGE || type == BOAT || type == TURRET || type == ASTRONEF)
                return 0;
        }
        cell = be32(image + PONTOON_MAP_PTR) + (uint32_t)hex;
    }
    int16_t dropped = 0;
    if (!image[cell]) {
        image[cell] = (uint8_t)unit_no;
        image[unit + UNIT_COL] = (uint8_t)col;
        image[unit + UNIT_ROW] = (uint8_t)row;
        if ((uint16_t)hex_holds(image, col, row, unit_no))
            sfx_00(image);
        else
            sfx_04(image);
        dropped = 1;
    }
    if (image[unit + UNIT_TYPE] == PONTOON)
        apply_tide_to_board(image);
    return dropped;
}

/* a unit put in `slot`'s astronef hold: its slot, the astronef as its transporter, facing gone, the hold's count up */
static void stow_in_hold(uint8_t *image, uint32_t unit, int16_t slot)
{
    image[unit + UNIT_SLOT] = (uint8_t)slot;
    wr16(image + unit + UNIT_TRANSPORTER, be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)slot * 2))));
    image[unit + UNIT_FACING] = FACING_GONE;
    uint32_t count = PLAYER_HOLD_COUNTS + (uint32_t)((int32_t)slot * 2);
    wr16(image + count, (uint16_t)(be16(image + count) + 1));
}

/* $17E4C: `unit_no` built into `slot`'s astronef: written at list[index], stuck and carried, stowed in the hold,
 * then its cargo emptied into the hold too -- a unit appended to the list and stowed (a crab or layer also
 * clearing the built unit's next cargo slot), ore counted in ORE_ABOARD with sfx_01 */
void build_unit(uint8_t *image, uint32_t list, int16_t unit_no, int16_t index, int16_t slot)
{
    image[list + (uint32_t)(int32_t)index] = (uint8_t)unit_no;
    uint32_t unit = unit_record(image, unit_no);
    image[unit + UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
    stow_in_hold(image, unit, slot);
    for (int16_t cargo_slot = 0; cargo_slot < CARGO_SLOTS; cargo_slot++) {
        uint16_t item = image[unit + UNIT_CARGO + (uint32_t)cargo_slot];
        if (!item)
            continue;
        image[unit + UNIT_CARGO + (uint32_t)cargo_slot] = 0;
        if (item >= ORE_FIRST) {
            sfx_01(image);
            uint32_t ore = ORE_ABOARD + (uint32_t)((int32_t)slot * 2);
            wr16(image + ore, (uint16_t)(be16(image + ore) + 1));
            continue;
        }
        image[list + (uint32_t)(int32_t)str_length(image, list)] = (uint8_t)item;
        uint32_t cargo = unit_record(image, (int16_t)item);
        stow_in_hold(image, cargo, slot);
        if (image[cargo + UNIT_TYPE] == LAYER || image[cargo + UNIT_TYPE] == CRAB) {
            cargo_slot++;                             /* its next cargo slot cleared and skipped too; from slot 3 the */
            image[unit + UNIT_CARGO + (uint32_t)cargo_slot] = 0;   /* clear lands on the next record's owner, as in the original */
        }
    }
}
