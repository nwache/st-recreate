/* board_setup module helpers, verified against the original by test/test_catalog.py (gen_hex.py). */
#include "machine.h"
#include "hex.h"
#include "players.h"
#include "cargo.h"
#include "crt0.h"
#include "misc.h"
#include "gfx.h"

/* $1899A: the terrain value indexes the table as a signed word */
uint32_t terrain_class(uint8_t *image, int16_t terrain)
{
    return image[TERRAIN_CLASSES + (uint32_t)(int32_t)terrain];
}

/* $18C9E: an odd column has no row 0 and no row 23 (half hexes) */
uint32_t hex_on_board(uint8_t *image, int16_t col, int16_t row)
{
    (void)image;
    if (col < 0 || col >= BOARD_COLS)
        return 0;
    int16_t odd = col & 1;
    return row >= odd && row < BOARD_ROWS - odd;
}

/* $18920: for kind 3 only, the reserve keeps at most 12 tanks, 3 crabs and 6 pontoons; the excess
 * unowned units get type 0xff */
void trim_reserve(uint8_t *image, int16_t kind)
{
    if (kind != TRIM_RESERVE_KIND)
        return;
    int16_t tanks = 0, crabs = 0, pontoons = 0;
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (image[unit + UNIT_OWNER])
            continue;
        uint8_t *type = image + unit + UNIT_TYPE;
        if (*type == TANK && ++tanks > RESERVE_MAX_TANKS)
            *type = TYPE_REMOVED;
        else if (*type == CRAB && ++crabs > RESERVE_MAX_CRABS)
            *type = TYPE_REMOVED;
        else if (*type == PONTOON && ++pontoons > RESERVE_MAX_PONTOONS)
            *type = TYPE_REMOVED;
    }
}

/* $1881A: walks the table from unit 1 with no end check until `count` units were handed over, as the
 * original does (its callers ask only for what the reserve holds) */
void give_units(uint8_t *image, int16_t count, int16_t type, int16_t player)
{
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t given = 0; given < count; unit += 1u << UNIT_RECORD_SHIFT)
        if (image[unit + UNIT_TYPE] == (uint16_t)type && !image[unit + UNIT_OWNER]) {
            image[unit + UNIT_OWNER] = (uint8_t)player;
            image[unit + UNIT_SLOT] = (uint8_t)player;
            given++;
        }
}

/* $18AB8: every hex flag cleared, except the off-board bit on the half hexes at odd columns' ends */
void init_hex_flags(uint8_t *image)
{
    uint32_t flags = be32(image + HEX_FLAGS_PTR);
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++) {
            uint16_t value = (col & 1) && (row == 0 || row == BOARD_ROWS - 1) ? HEX_OFF_BOARD : 0;
            wr16(image + (flags + (uint32_t)(col * BOARD_ROWS + row) * HEX_FLAG_BYTES), value);
        }
}

/* $1885E: the player's hold list is rebuilt from the units of its slot: combat units and carriers go
 * aboard (flags 5, carried by the astronef), turrets and the astronef itself are set free (flags 2).
 * Then, whatever its slot, the first pontoon with no transporter goes aboard too, as owner 5. The list
 * is appended to from its start; what was there past the new entries stays. */
void fill_player_unit_list(uint8_t *image, int16_t player)
{
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    uint32_t list = be32(image + (PLAYER_UNIT_LISTS + (uint32_t)((int32_t)player * 4)));
    uint16_t astronef = be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)player * 2)));
    int pontoon_taken = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (image[unit + UNIT_SLOT] == (uint16_t)player) {
            switch (image[unit + UNIT_TYPE]) {
            case TANK: case SUPER_TANK: case BOAT: case CRAB: case BARGE: case LAYER:
                image[list++] = (uint8_t)n;
                image[unit + UNIT_FLAGS] = FLAGS_ABOARD;
                wr16(image + unit + UNIT_TRANSPORTER, astronef);
                break;
            case TURRET: case ASTRONEF:
                image[unit + UNIT_FLAGS] = FLAG_FREE;
                break;
            default:
                break;
            }
        }
        if (image[unit + UNIT_TYPE] == PONTOON && !be16(image + unit + UNIT_TRANSPORTER) && !pontoon_taken) {
            image[list++] = (uint8_t)n;
            image[unit + UNIT_FLAGS] = FLAGS_ABOARD;
            wr16(image + unit + UNIT_TRANSPORTER, astronef);
            image[unit + UNIT_OWNER] = NEUTRAL_OWNER;
            pontoon_taken = 1;
        }
    }
}

/* $18E8E: the hex is within the unit's shot range and not its own hex: range 2, 3 for a super tank or a
 * tank on a mountain (hex flag 4 of its own hex) */
uint32_t hex_in_fire_range(uint8_t *image, int16_t unit_no, int16_t col, int16_t row)
{
    uint32_t unit = unit_record(image, unit_no);
    int16_t unit_col = (int8_t)image[unit + UNIT_COL], unit_row = (int8_t)image[unit + UNIT_ROW];
    int16_t range = fire_range(image, unit, unit_col, unit_row);
    int16_t distance = hex_distance(image, col, row, unit_col, unit_row);
    return distance != 0 && distance <= range;
}

/* $18686: the unit types by index, then each player's starting force */
void init_unit_table(uint8_t *image)
{
    /* the first index past each type's range, 1..84 */
    static const struct { int16_t end; uint8_t type; } ranges[] = {
        {CRAB_FIRST, TANK}, {SUPER_TANK_FIRST, CRAB}, {LAYER_FIRST, SUPER_TANK}, {BARGE_FIRST, LAYER}, {BARGE_END, BARGE},
        {BOAT_FIRST, TURRET}, {PONTOON_FIRST, BOAT}, {ASTRONEF_FIRST, PONTOON}, {ASTRONEF_END, ASTRONEF}};
    /* what give_units hands each player, before and after its turrets: {count, type} */
    static const struct { int16_t count, type; } before[] = {{4, TANK}, {2, BOAT}, {1, SUPER_TANK}, {1, LAYER},
                                                             {1, ASTRONEF}};
    static const struct { int16_t count, type; } after[] = {{1, BARGE}, {1, CRAB}};
    uint32_t first = be32(image + UNIT_FIRST_PTR);
    crt_memset(image, first, UNIT_TABLE_CLEARED << UNIT_RECORD_SHIFT, 0);
    uint32_t unit = first;
    unsigned range = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        while (n >= ranges[range].end)
            range++;
        if (ranges[range].type == PONTOON) {
            image[unit + UNIT_SLOT] = NEUTRAL_OWNER;
            image[unit + UNIT_OWNER] = 0;
        }
        image[unit + UNIT_FACING] = FACING_GONE;
        image[unit + UNIT_TYPE] = ranges[range].type;
    }
    int16_t players = (int16_t)be16(image + NUM_PLAYERS);
    for (int16_t player = 1; player <= players; player++) {
        for (unsigned i = 0; i < sizeof before / sizeof before[0]; i++)
            give_units(image, before[i].count, before[i].type, player);
        unit = be32(image + UNIT_FIRST_PTR);
        for (int16_t n = 1, turrets = 0; turrets < TURRETS_PER_ASTRONEF; n++, unit += 1u << UNIT_RECORD_SHIFT)
            if (image[unit + UNIT_TYPE] == TURRET && !image[unit + UNIT_OWNER]) {
                image[unit + UNIT_OWNER] = (uint8_t)player;
                image[unit + UNIT_SLOT] = (uint8_t)player;
                wr16(image + (PLAYER_TURRETS + (uint32_t)((int32_t)player * PLAYER_TURRET_STRIDE + turrets * 2)),
                     (uint16_t)n);
                turrets++;
            }
        for (unsigned i = 0; i < sizeof after / sizeof after[0]; i++)
            give_units(image, after[i].count, after[i].type, player);
    }
    unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT)
        if (image[unit + UNIT_TYPE] == ASTRONEF && image[unit + UNIT_OWNER])
            wr16(image + PLAYER_ASTRONEF + 2u * image[unit + UNIT_OWNER], (uint16_t)n);
    trim_reserve(image, players);
}

/* $19188: unless the unit is stuck, every on-board hex at EXACTLY its range (2, 3 for a super tank or a tank
 * on a mountain) whose byte in the owner's ai_hex_scores is 2 loses the owner's bit in hex_flags */
void mark_fire_zone(uint8_t *image, uint32_t unit)
{
    if (image[unit + UNIT_FLAGS] & FLAG_STUCK)
        return;
    int16_t col = (int8_t)image[unit + UNIT_COL], row = (int8_t)image[unit + UNIT_ROW];
    uint32_t flags = be32(image + HEX_FLAGS_PTR);
    int16_t range = fire_range(image, unit, col, row);
    uint32_t rows = (col & 1) ? RING_ROW_DELTAS_ODD : RING_ROW_DELTAS_EVEN;
    uint8_t owner = image[unit + UNIT_OWNER];
    uint16_t keep = (uint16_t)~be16(image + PLAYER_BIT + 2u * owner);
    uint32_t scores = be32(image + AI_HEX_SCORES + 4u * owner);
    for (int16_t i = 0; i < RING_ENTRIES; i++) {
        int16_t hex_col = (int16_t)(col + (int8_t)image[RING_COL_DELTAS + (uint32_t)i]);
        int16_t hex_row = (int16_t)(row + (int8_t)image[rows + (uint32_t)i]);
        int16_t distance = (int8_t)image[RING_DISTANCES + (uint32_t)i];
        if (!(uint16_t)hex_on_board(image, hex_col, hex_row) || distance != range)
            continue;
        int32_t hex = (int32_t)hex_col * BOARD_ROWS + hex_row;
        if (image[scores + (uint32_t)hex] != SCORE_IN_RANGE)
            continue;
        uint32_t word_at = flags + (uint32_t)hex * HEX_FLAG_BYTES;
        wr16(image + word_at, (uint16_t)(be16(image + word_at) & keep));
    }
}

/* $18CE2: how many of the player's free combat units in the ring around (col, row) can reach it -- each by
 * its own range: 2, 3 for a super tank or a tank standing on a mountain. Two hexes are left out (the
 * callers' own units). */
int16_t hexes_in_range(uint8_t *image, int16_t col, int16_t row, int16_t skip_col, int16_t skip_row, int16_t skip2_col,
                       int16_t skip2_row, int16_t player)
{
    uint32_t rows = (col & 1) ? RING_ROW_DELTAS_ODD : RING_ROW_DELTAS_EVEN;
    uint32_t units = be32(image + UNIT_MAP_PTR), table = be32(image + UNIT_TABLE_PTR);
    int16_t count = 0;
    for (int16_t i = 0; i < RING_ENTRIES; i++) {
        int16_t hex_col = (int16_t)(col + (int8_t)image[RING_COL_DELTAS + (uint32_t)i]);
        int16_t hex_row = (int16_t)(row + (int8_t)image[rows + (uint32_t)i]);
        int16_t distance = (int8_t)image[RING_DISTANCES + (uint32_t)i];
        if (!(uint16_t)hex_on_board(image, hex_col, hex_row) || (hex_col == skip_col && hex_row == skip_row)
            || (hex_col == skip2_col && hex_row == skip2_row))
            continue;
        int32_t hex = (int32_t)hex_col * BOARD_ROWS + hex_row;
        int16_t occupant = image[units + (uint32_t)hex];
        if (occupant == 0 || occupant >= ORE_FIRST)
            continue;
        uint32_t unit = table + ((uint32_t)occupant << UNIT_RECORD_SHIFT);
        if (image[unit + UNIT_OWNER] != (uint16_t)player || (image[unit + UNIT_FLAGS] & FLAG_STUCK))
            continue;
        uint8_t type = image[unit + UNIT_TYPE];
        if (type != TANK && type != SUPER_TANK && type != BOAT && type != TURRET)
            continue;
        if (distance <= fire_range(image, unit, hex_col, hex_row))
            count++;
    }
    return count;
}

/* $18B0A: the map (a byte per hex) counts, for every hex, how many of the player's combat units -- not
 * destroyed or stuck, standing on their own hex -- can reach it: within 2 (the 19-entry table), within 3
 * for a super tank or a tank on a mountain (the 37-entry one), the unit's own hex left out */
void build_fire_coverage_map(uint8_t *image, int16_t player, uint32_t map)
{
    crt_memset(image, map, BOARD_HEXES, 0);
    wr16(image + COVERAGE_UNIT_LIMIT, UNIT_COUNT);
    uint32_t units = be32(image + UNIT_MAP_PTR);
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < (int16_t)be16(image + COVERAGE_UNIT_LIMIT); n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (image[unit + UNIT_OWNER] != (uint16_t)player || (image[unit + UNIT_FLAGS] & (FLAG_DESTROYED | FLAG_STUCK))
            || image[unit + UNIT_TYPE] > TURRET)
            continue;
        int16_t col = (int8_t)image[unit + UNIT_COL], row = (int8_t)image[unit + UNIT_ROW];
        int32_t own = (int32_t)col * BOARD_ROWS + row;
        if (image[units + (uint32_t)own] != (uint16_t)n)
            continue;
        int far = fire_range(image, unit, col, row) == FIRE_RANGE_FAR;
        uint32_t cols = far ? RING_COL_DELTAS : NEAR_COL_DELTAS;
        uint32_t rows = far ? ((col & 1) ? RING_ROW_DELTAS_ODD : RING_ROW_DELTAS_EVEN)
                            : ((col & 1) ? NEAR_ROW_DELTAS_ODD : NEAR_ROW_DELTAS_EVEN);
        int16_t entries = far ? RING_ENTRIES : NEAR_ENTRIES;
        for (int16_t i = 0; i < entries; i++) {
            int16_t hex_col = (int16_t)(col + (int8_t)image[cols + (uint32_t)i]);
            int16_t hex_row = (int16_t)(row + (int8_t)image[rows + (uint32_t)i]);
            if ((hex_col == col && hex_row == row) || !(uint16_t)hex_on_board(image, hex_col, hex_row))
                continue;
            image[map + (uint32_t)((int32_t)hex_col * BOARD_ROWS + hex_row)]++;
        }
    }
}

/* $189B2: every on-board hex's flags from the tide and its terrain class (a pontoon on sea, reef or mountain
 * class makes it land; an occupied hex gets HEX_OCCUPIED); then each player's fire coverage, and each
 * active player's bit on the hexes it covers at least twice */
void apply_tide_to_board(uint8_t *image)
{
    uint32_t flags = be32(image + HEX_FLAGS_PTR), terrain = be32(image + MAP_CURRENT_PTR);
    uint32_t pontoons = be32(image + PONTOON_MAP_PTR), units = be32(image + UNIT_MAP_PTR);
    int16_t tide = (int16_t)be16(image + TIDE);
    for (uint32_t hex = 0; hex < BOARD_HEXES; hex++) {
        uint32_t word_at = flags + hex * HEX_FLAG_BYTES;
        if (be16(image + word_at) == HEX_OFF_BOARD)
            continue;
        int16_t class = (int16_t)terrain_class(image, image[terrain + hex]);
        wr16(image + word_at, be16(image + (TIDE_TERRAIN_FLAGS + (uint32_t)((int32_t)tide * TIDE_ROW_BYTES + class * 2))));
        if (image[pontoons + hex] && (class == TERRAIN_SEA || class == TERRAIN_REEF || class == TERRAIN_MOUNTAIN))
            wr16(image + word_at, HEX_FLAGS_LAND);
        if (image[units + hex])
            image[word_at + 1] |= HEX_OCCUPIED;
    }
    for (int16_t player = 1; player <= MAX_PLAYERS; player++)
        build_fire_coverage_map(image, player, be32(image + AI_HEX_SCORES + 4u * (uint32_t)player));
    for (int16_t player = 1; player <= MAX_PLAYERS; player++) {
        if (!be16(image + PLAYER_ACTIVE + 2u * (uint32_t)player))
            continue;
        uint16_t bit = be16(image + PLAYER_BIT + 2u * (uint32_t)player);
        uint32_t scores = be32(image + AI_HEX_SCORES + 4u * (uint32_t)player);
        for (uint32_t hex = 0; hex < BOARD_HEXES; hex++) {
            uint32_t word_at = flags + hex * HEX_FLAG_BYTES;
            if (be16(image + word_at) != HEX_OFF_BOARD && image[scores + hex] >= COVERED)
                wr16(image + word_at, (uint16_t)(be16(image + word_at) | bit));
        }
    }
}

/* $18F22: how many of the player's combat units (type <= TURRET, unsigned) that are not stuck stand next to
 * (col, row); *slot_out = the owner slot of the last. An off-board direction tests the PREVIOUS neighbour
 * again: the original skips only the step, not the test (before any step it tests stack garbage, which the
 * C reads as (col, row); the cases start on a hex whose direction 0 is on the board). */
int16_t count_adjacent_combat_units(uint8_t *image, int16_t player, int16_t col, int16_t row, uint32_t slot_out)
{
    int16_t count = 0, next_col = col, next_row = row;
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if ((uint16_t)hex_step_on_board(image, col, row, dir)) {
            next_col = col;
            next_row = row;
            hex_neighbour(image, &next_col, &next_row, dir);
        }
        int16_t occupant = image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)next_col * BOARD_ROWS + next_row)];
        if (occupant == 0 || occupant >= ORE_FIRST)
            continue;
        uint32_t unit = unit_record(image, occupant);
        if (image[unit + UNIT_TYPE] > TURRET || image[unit + UNIT_OWNER] != (uint16_t)player
            || (image[unit + UNIT_FLAGS] & FLAG_STUCK))
            continue;
        count++;
        wr16(image + slot_out, image[unit + UNIT_SLOT]);
    }
    return count;
}

#define PAIR_LIST_MAX       (2 * HEX_DIRECTIONS)

/* $18FEC: count_adjacent_combat_units around (col, row) then (col2, row2), each unit counted once -- meant
 * to be. In the second pass the duplicate test compares list[dir], the entry at the DIRECTION's index, with the
 * unit (a bug in the original, kept), so a unit next to both hexes is mostly counted twice. The off-board
 * re-test of the previous neighbour carries over from the first pass into the second; before any step the
 * original tests uninitialised stack, which (col, row) only stands in for -- the cases exclude those inputs. */
int16_t count_combat_units_next_to_pair(uint8_t *image, int16_t player, int16_t col, int16_t row, int16_t col2,
                                        int16_t row2, uint32_t slot_out)
{
    int16_t listed[PAIR_LIST_MAX] = {0}, count = 0, next_col = col, next_row = row;
    for (int pass = 0; pass < 2; pass++, col = col2, row = row2)
        for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
            if ((uint16_t)hex_step_on_board(image, col, row, dir)) {
                next_col = col;
                next_row = row;
                hex_neighbour(image, &next_col, &next_row, dir);
            }
            int16_t occupant = image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)next_col * BOARD_ROWS + next_row)];
            if (occupant == 0 || occupant >= ORE_FIRST)
                continue;
            uint32_t unit = unit_record(image, occupant);
            if (image[unit + UNIT_TYPE] > TURRET || image[unit + UNIT_OWNER] != (uint16_t)player
                || (image[unit + UNIT_FLAGS] & FLAG_STUCK))
                continue;
            int seen = 0;
            for (int16_t i = 0; pass && i < count && !seen; i++)
                seen = listed[dir] == occupant;
            if (seen)
                continue;
            listed[count++] = occupant;
            wr16(image + slot_out, image[unit + UNIT_SLOT]);
        }
    return count;
}

/* $18532 (asm): one pixel into the back screen, each plane's bit set or cleared by the colour's bit for it.
 * The row and group offsets are words, as the original's adda.w adds them. */
void plot_pixel(uint8_t *image, int16_t x, int16_t y, int16_t colour)
{
    uint32_t group = be32(image + SCREEN_BACK_PTR) + (uint32_t)(int32_t)(int16_t)(y * SCREEN_ROW_BYTES)
                     + (uint32_t)(int32_t)(int16_t)((x >> 1) & ~(GROUP_BYTES - 1));
    uint16_t bit = be16(image + PIXEL_BITS + 2u * (uint32_t)(x & (PIXEL_GROUP - 1)));
    colour &= COLOUR_MASK;
    for (uint32_t plane = 0; plane < PLANES; plane++, group += 2) {
        uint16_t word = be16(image + group);
        wr16(image + group, (uint16_t)((colour >> plane) & 1 ? word | bit : word & ~bit));
    }
}
