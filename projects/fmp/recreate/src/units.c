/* units module: cargo slots, unit lists and rect tables, verified against the original by
 * atari/splice/test_splice.py (gen_units.py). Counters are words, as in the original. */
#include "machine.h"
#include "units.h"
#include "players.h"
#include "hex.h"
#include "cargo.h"
#include "misc.h"
#include "scores.h"
#include "sound.h"
#include "regs.h"
#include "world_state.h"

/* The first native functions (STATUS.md, "native rewrite, step 3"): no `image`, their pointers are real addresses.
 * A caller still on the image model passes `image + address`, which is the same pointer on the ST (image = 0). */

/* $17A2C */
int16_t str_length(const char *text)
{
    int16_t length = 0;
    while (*text++)
        length++;
    return length;
}

/* $17A50: -1 when all four slots hold something */
int16_t first_free_cargo_slot(const uint8_t *unit)
{
    for (int16_t slot = 0; slot < CARGO_SLOTS; slot++)
        if (!unit[UNIT_CARGO + slot])
            return slot;
    return -1;
}

/* $17A82: bubble passes until no slot moves, so the empty slots end up last */
void compact_cargo(uint8_t *unit)
{
    uint8_t *cargo = unit + UNIT_CARGO;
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
void translate_rect_table(int16_t dx, int16_t dy, uint8_t *dst, const uint8_t *src)
{
    /* x_min, x_max, y_min, y_max, in the original's order (it matters if the tables overlap) */
    static const uint8_t field[] = {2, 4, 6, 8};
    for (;; dst += RECT_TABLE_STRIDE, src += RECT_TABLE_STRIDE) {
        wr16(dst, be16(src));
        for (int i = 0; i < 4; i++)
            wr16(dst + field[i], (uint16_t)(be16(src + field[i]) + (i < 2 ? dx : dy)));
        if (be16(dst) == RECT_TABLE_END)
            return;
    }
}

/* $17F8C. The original keeps the last occupied index in d5, which it never sets for an EMPTY list: the
 * bubble pass then runs to whatever the caller left in d5 (include/regs.h), past the list. */
void sort_unit_list(uint8_t *list)
{
    int16_t last = reg_low(fmp_regs.d5);
    for (int16_t i = 0; i < UNIT_LIST_SPAN; i++)
        if (list[i])
            last = i;
    int moved;
    do {
        moved = 0;
        for (int16_t i = 0; i < last; i++)
            if (!list[i] && list[i + 1]) {
                list[i] = list[i + 1];
                list[i + 1] = 0;
                moved = 1;
            }
    } while (moved);
}

/* $17FE2 */
int16_t count_unit_list(const uint8_t *list)
{
    int16_t count = 0;
    for (int16_t i = 0; i < UNIT_LIST_SPAN; i++)
        if (list[i])
            count++;
    return count;
}

/* $17C2E: what a transporter picks up on the hex -- the player's own unit there (never a turret or an
 * astronef: 0), its hex (both for a barge) cleared; else the item on the pontoon map, taken off it. The board
 * flags are reapplied after either. 0 when there is nothing to take. */
int16_t pick_up_at(int16_t col, int16_t row, int16_t player)
{
    int32_t hex = (int32_t)col * BOARD_ROWS + row;
    int16_t occupant = unit_map[hex];
    const uint8_t *unit = unit_record_at(occupant);
    if (occupant && unit[UNIT_OWNER] == (uint16_t)player) {
        if (unit[UNIT_TYPE] == TURRET || unit[UNIT_TYPE] == ASTRONEF)
            return 0;
        if (unit[UNIT_TYPE] == BARGE) {
            unit_map[(int32_t)(int8_t)unit[UNIT_COL] * BOARD_ROWS + (int8_t)unit[UNIT_ROW]] = 0;
            unit_map[(int32_t)(int8_t)unit[UNIT_COL2] * BOARD_ROWS + (int8_t)unit[UNIT_ROW2]] = 0;
        } else {
            unit_map[hex] = 0;
        }
        apply_tide_to_board(LEGACY_IMAGE);
        return occupant;
    }
    int16_t item = pontoon_map[hex];
    if (!item)
        return 0;
    pontoon_map[hex] = 0;
    apply_tide_to_board(LEGACY_IMAGE);
    return item;
}

static int32_t board_index(int16_t col, int16_t row)
{
    return (int32_t)col * BOARD_ROWS + row;
}

static int16_t class_at(const uint8_t *map, int16_t col, int16_t row)
{
    return (int16_t)terrain_class(LEGACY_IMAGE, map[board_index(col, row)]);
}

static uint8_t zone_at(int16_t col, int16_t row)
{
    return landing_zone_map[board_index(col, row)];
}

static int is_water_class(int16_t class)
{
    return class == TERRAIN_SEA || class == TERRAIN_REEF;
}

/* $17AEE: a sea or reef hex of the normal-tide map with a neighbour that is neither and lies in the
 * player's landing zone */
uint32_t check_coast_hex(int16_t col, int16_t row, int16_t player)
{
    if (!is_water_class(class_at(map_normal, col, row)))
        return 0;
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(LEGACY_IMAGE, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(LEGACY_IMAGE, &next_col, &next_row, dir);
        if (!is_water_class(class_at(map_normal, next_col, next_row))
            && zone_at(next_col, next_row) == (uint16_t)player)
            return 1;
    }
    return 0;
}

/* $18142: a neighbour whose terrain at the current tide gives the hex_flags HEX_FLAGS_LAND or
 * HEX_MOUNTAIN (a mountain) */
uint32_t hex_touches_land(int16_t col, int16_t row)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(LEGACY_IMAGE, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(LEGACY_IMAGE, &next_col, &next_row, dir);
        int16_t class = class_at(map_current, next_col, next_row);
        int16_t flags = tide_terrain_table[(int32_t)tide * TERRAIN_CLASS_COUNT + class];
        if (flags == HEX_FLAGS_LAND || flags == HEX_MOUNTAIN)
            return 1;
    }
    return 0;
}

/* $181E6: a neighbour in the player's landing zone */
uint32_t hex_touches_zone(int16_t col, int16_t row, int16_t player)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(LEGACY_IMAGE, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(LEGACY_IMAGE, &next_col, &next_row, dir);
        if (zone_at(next_col, next_row) == (uint16_t)player)
            return 1;
    }
    return 0;
}

/* $1825E: zone_overlay_map = 1 on the hexes bordering the player's landing zone, 0 elsewhere (the zone
 * itself included) */
void clear_zone_overlay(int16_t player)
{
    uint8_t *overlay = zone_overlay_map;
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++, overlay++)
            *overlay = zone_at(col, row) != (uint16_t)player && (uint16_t)hex_touches_zone(col, row, player);
}

/* $182D6: zone_overlay_map = 1 on every zone hex with an on-board neighbour outside its zone (the zone's
 * edge), 0 elsewhere */
void build_zone_overlay(void)
{
    uint8_t *overlay = zone_overlay_map;
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++, overlay++) {
            uint8_t zone = zone_at(col, row);
            *overlay = 0;
            if (!zone)
                continue;
            for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
                if (!(uint16_t)hex_step_on_board(LEGACY_IMAGE, col, row, dir))
                    continue;
                int16_t next_col = col, next_row = row;
                hex_neighbour(LEGACY_IMAGE, &next_col, &next_row, dir);
                if (zone_at(next_col, next_row) != zone) {
                    *overlay = 1;
                    break;
                }
            }
        }
}

/* $180A0: a chain of pontoons from a neighbour of (col, row) reaches a hex next to land (hex_touches_land).
 * Recursive: each pontoon is lifted off pontoon_map while its own neighbours are searched, and put back. */
uint32_t adjacent_pontoon(int16_t col, int16_t row)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(LEGACY_IMAGE, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(LEGACY_IMAGE, &next_col, &next_row, dir);
        uint8_t *at = pontoon_map + board_index(next_col, next_row);
        uint8_t pontoon = *at;
        if (!pontoon)
            continue;
        if ((uint16_t)hex_touches_land(next_col, next_row))
            return 1;
        *at = 0;
        uint32_t found = (uint16_t)adjacent_pontoon(next_col, next_row);
        *at = pontoon;
        if (found)
            return 1;
    }
    return 0;
}

/* $18010: the pontoon rule -- a pontoon with no land neighbour and no chain to one is destroyed with the unit on
 * its hex; the scan starts over from the first hex after each loss, until none is lost */
void drop_unconnected_pontoons(void)
{
restart:
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++) {
            uint8_t *at = pontoon_map + board_index(col, row);
            uint8_t pontoon = *at;
            if (!pontoon || (uint16_t)hex_touches_land(col, row))
                continue;
            *at = 0;
            if ((uint16_t)adjacent_pontoon(col, row)) {
                *at = pontoon;
                continue;
            }
            destroy_unit(LEGACY_IMAGE, pontoon);
            uint8_t *unit_at = unit_map + board_index(col, row);
            uint8_t occupant = *unit_at;
            if (occupant) {
                *unit_at = 0;
                destroy_unit(LEGACY_IMAGE, occupant);
            }
            *at = 0;
            goto restart;
        }
}

/* $17D2A: `unit_no` set down at (col, row) if the hex is free -- on the unit map, or for a pontoon on the pontoon
 * map, unless a boat, barge, turret or astronef stands there -- with the step sound (sfx_00 when the hex now
 * holds it, else sfx_04); a pontoon redoes the board's tide. 1 when it was set down. */
int16_t can_drop_at(int16_t col, int16_t row, int16_t unit_no)
{
    uint8_t *unit = unit_record_at(unit_no);
    int32_t hex = board_index(col, row);
    uint8_t *cell = unit_map + hex;
    if (unit[UNIT_TYPE] == PONTOON) {
        uint16_t occupant = *cell;
        if (occupant && occupant < ORE_FIRST) {
            uint8_t type = unit_record_at((int16_t)occupant)[UNIT_TYPE];
            if (type == BARGE || type == BOAT || type == TURRET || type == ASTRONEF)
                return 0;
        }
        cell = pontoon_map + hex;
    }
    int16_t dropped = 0;
    if (!*cell) {
        *cell = (uint8_t)unit_no;
        unit[UNIT_COL] = (uint8_t)col;
        unit[UNIT_ROW] = (uint8_t)row;
        if ((uint16_t)hex_holds(LEGACY_IMAGE, col, row, unit_no))
            sfx_00(LEGACY_IMAGE);
        else
            sfx_04(LEGACY_IMAGE);
        dropped = 1;
    }
    if (unit[UNIT_TYPE] == PONTOON)
        apply_tide_to_board(LEGACY_IMAGE);
    return dropped;
}

/* a unit put in `slot`'s astronef hold: its slot, the astronef as its transporter, facing gone, the hold's count up */
static void stow_in_hold(uint8_t *unit, int16_t slot)
{
    unit[UNIT_SLOT] = (uint8_t)slot;
    wr16(unit + UNIT_TRANSPORTER, (uint16_t)player_astronef[slot]);
    unit[UNIT_FACING] = FACING_GONE;
    player_hold_counts[slot]++;
}

/* $17E4C: `unit_no` built into `slot`'s astronef: written at list[index], stuck and carried, stowed in the hold,
 * then its cargo emptied into the hold too -- a unit appended to the list and stowed (a crab or layer also
 * clearing the built unit's next cargo slot), ore counted in ore_aboard with sfx_01 */
void build_unit(uint8_t *list, int16_t unit_no, int16_t index, int16_t slot)
{
    list[index] = (uint8_t)unit_no;
    uint8_t *unit = unit_record_at(unit_no);
    unit[UNIT_FLAGS] = FLAG_STUCK | FLAG_CARRIED;
    stow_in_hold(unit, slot);
    for (int16_t cargo_slot = 0; cargo_slot < CARGO_SLOTS; cargo_slot++) {
        uint16_t item = unit[UNIT_CARGO + cargo_slot];
        if (!item)
            continue;
        unit[UNIT_CARGO + cargo_slot] = 0;
        if (item >= ORE_FIRST) {
            sfx_01(LEGACY_IMAGE);
            ore_aboard[slot]++;
            continue;
        }
        list[str_length((const char *)list)] = (uint8_t)item;
        uint8_t *cargo = unit_record_at((int16_t)item);
        stow_in_hold(cargo, slot);
        if (cargo[UNIT_TYPE] == LAYER || cargo[UNIT_TYPE] == CRAB) {
            cargo_slot++;                             /* its next cargo slot cleared and skipped too; from slot 3 the */
            unit[UNIT_CARGO + cargo_slot] = 0;        /* clear lands on the next record's owner, as in the original */
        }
    }
}
