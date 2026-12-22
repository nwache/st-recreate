/* The board set-up: terrain classes, the unit table's start, hex flags and fire coverage, verified against the original
 * on the target (make test; gen_hex.py and the batches' generators). Native (batch 132): the terrain class table, the
 * pixel bits and the seven ring tables are defined here, pinned (include/fmp_at.h); the player arrays in world_state.c.
 * A unit is its record (unit_record_at), a hex's map entry board_index(col, row). */
#include "machine.h"
#include "fmp_at.h"
#include "hex.h"
#include "players.h"
#include "cargo.h"
#include "crt0.h"
#include "misc.h"
#include "gfx.h"
#include "screen.h"
#include "world_state.h"

FMP_AT(0x28fde) const uint8_t terrain_classes[TERRAIN_VALUES] = {
    1, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 2, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 0, 1, 2, 3, 3, 0,
    3, 2, 2, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0,
};
FMP_AT(0x28fbe) const uint16_t pixel_bits[PIXEL_GROUP] = {
    0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100,
    0x0080, 0x0040, 0x0020, 0x0010, 0x0008, 0x0004, 0x0002, 0x0001,
};
FMP_AT(0x29353) const int8_t ring_distances[RING_ENTRIES] = {
    3, 3, 3, 3, 3, 2, 2, 2, 3, 3, 2, 1, 1, 2, 3, 3, 2, 1, 0,
    1, 2, 3, 3, 2, 1, 1, 2, 3, 3, 2, 2, 2, 3, 3, 3, 3, 3,
};
FMP_AT(0x29378) const int8_t ring_col_deltas[RING_ENTRIES] = {
    -3, -3, -3, -3, -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, -1, 0, 0, 0, 0,
    0, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3,
};
FMP_AT(0x2939d) const int8_t near_col_deltas[NEAR_ENTRIES] = {
    -2, -2, -2, -1, -1, -1, -1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
};
FMP_AT(0x293b0) const int8_t ring_row_deltas_odd[RING_ENTRIES] = {
    -2, -1, 0, 1, -2, -1, 0, 1, 2, -3, -2, -1, 0, 1, 2, -3, -2, -1, 0,
    1, 2, 3, -3, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1,
};
FMP_AT(0x293d5) const int8_t ring_row_deltas_even[RING_ENTRIES] = {
    -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, 3, -3, -2, -1, 0,
    1, 2, 3, -2, -1, 0, 1, 2, 3, -2, -1, 0, 1, 2, -1, 0, 1, 2,
};
FMP_AT(0x293fa) const int8_t near_row_deltas_odd[NEAR_ENTRIES] = {
    -1, 0, 1, -2, -1, 0, 1, -2, -1, 0, 1, 2, -2, -1, 0, 1, -1, 0, 1,
};
FMP_AT(0x2940d) const int8_t near_row_deltas_even[NEAR_ENTRIES] = {
    -1, 0, 1, -1, 0, 1, 2, -2, -1, 0, 1, 2, -1, 0, 1, 2, -1, 0, 1,
};

FMP_AT(0x2b1a0) int16_t coverage_unit_limit;

/* the record after `unit`: the tables run from unit_first, a record per unit number */
#define NEXT_UNIT(unit) ((unit) += 1u << UNIT_RECORD_SHIFT)

/* $1899A: the terrain value indexes the table as a signed word */
uint32_t terrain_class(int16_t terrain)
{
    return terrain_classes[terrain];
}

/* $18C9E: an odd column has no row 0 and no row 23 (half hexes) */
uint32_t hex_on_board(int16_t col, int16_t row)
{
    if (col < 0 || col >= BOARD_COLS)
        return 0;
    int16_t odd = col & 1;
    return row >= odd && row < BOARD_ROWS - odd;
}

/* $18920: for kind 3 only, the reserve keeps at most 12 tanks, 3 crabs and 6 pontoons; the excess
 * unowned units get type 0xff */
void trim_reserve(int16_t kind)
{
    if (kind != TRIM_RESERVE_KIND)
        return;
    int16_t tanks = 0, crabs = 0, pontoons = 0;
    uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, NEXT_UNIT(unit)) {
        if (unit[UNIT_OWNER])
            continue;
        uint8_t *type = unit + UNIT_TYPE;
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
void give_units(int16_t count, int16_t type, int16_t player)
{
    uint8_t *unit = unit_first;
    for (int16_t given = 0; given < count; NEXT_UNIT(unit))
        if (unit[UNIT_TYPE] == (uint16_t)type && !unit[UNIT_OWNER]) {
            unit[UNIT_OWNER] = (uint8_t)player;
            unit[UNIT_SLOT] = (uint8_t)player;
            given++;
        }
}

/* $18AB8: every hex flag cleared, except the off-board bit on the half hexes at odd columns' ends */
void init_hex_flags(void)
{
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++)
            hex_flags[board_index(col, row)] = (col & 1) && (row == 0 || row == BOARD_ROWS - 1) ? HEX_OFF_BOARD : 0;
}

/* a unit goes aboard its player's astronef: onto the hold list, carried (flags 5) by the astronef */
static uint8_t *put_aboard(uint8_t *list, uint8_t *unit, int16_t n, int16_t astronef)
{
    *list++ = (uint8_t)n;
    unit[UNIT_FLAGS] = FLAGS_ABOARD;
    wr16(unit + UNIT_TRANSPORTER, (uint16_t)astronef);
    return list;
}

/* $1885E: the player's hold list is rebuilt from the units of its slot: combat units and carriers go
 * aboard (flags 5, carried by the astronef), turrets and the astronef itself are set free (flags 2).
 * Then, whatever its slot, the first pontoon with no transporter goes aboard too, as owner 5. The list
 * is appended to from its start; what was there past the new entries stays. */
void fill_player_unit_list(int16_t player)
{
    uint8_t *unit = unit_first, *list = player_unit_lists[player];
    int16_t astronef = player_astronef[player];
    int pontoon_taken = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, NEXT_UNIT(unit)) {
        if (unit[UNIT_SLOT] == (uint16_t)player) {
            switch (unit[UNIT_TYPE]) {
            case TANK: case SUPER_TANK: case BOAT: case CRAB: case BARGE: case LAYER:
                list = put_aboard(list, unit, n, astronef);
                break;
            case TURRET: case ASTRONEF:
                unit[UNIT_FLAGS] = FLAG_FREE;
                break;
            default:
                break;
            }
        }
        if (unit[UNIT_TYPE] == PONTOON && !be16(unit + UNIT_TRANSPORTER) && !pontoon_taken) {
            list = put_aboard(list, unit, n, astronef);
            unit[UNIT_OWNER] = NEUTRAL_OWNER;
            pontoon_taken = 1;
        }
    }
}

/* $18E8E: the hex is within the unit's shot range and not its own hex: range 2, 3 for a super tank or a
 * tank on a mountain (hex flag 4 of its own hex) */
uint32_t hex_in_fire_range(int16_t unit_no, int16_t col, int16_t row)
{
    const uint8_t *unit = unit_record_at(unit_no);
    int16_t unit_col = (int8_t)unit[UNIT_COL], unit_row = (int8_t)unit[UNIT_ROW];
    int16_t range = unit_fire_range(unit, unit_col, unit_row);
    int16_t distance = hex_distance(col, row, unit_col, unit_row);
    return distance != 0 && distance <= range;
}

/* $18686: the unit types by index, then each player's starting force */
void init_unit_table(void)
{
    /* the first index past each type's range, 1..84 */
    static const struct { int16_t end; uint8_t type; } ranges[] = {
        {CRAB_FIRST, TANK}, {SUPER_TANK_FIRST, CRAB}, {LAYER_FIRST, SUPER_TANK}, {BARGE_FIRST, LAYER}, {BARGE_END, BARGE},
        {BOAT_FIRST, TURRET}, {PONTOON_FIRST, BOAT}, {ASTRONEF_FIRST, PONTOON}, {ASTRONEF_END, ASTRONEF}};
    /* what give_units hands each player, before and after its turrets: {count, type} */
    static const struct { int16_t count, type; } before[] = {{4, TANK}, {2, BOAT}, {1, SUPER_TANK}, {1, LAYER},
                                                             {1, ASTRONEF}};
    static const struct { int16_t count, type; } after[] = {{1, BARGE}, {1, CRAB}};
    crt_memset(unit_first, UNIT_TABLE_CLEARED << UNIT_RECORD_SHIFT, 0);
    uint8_t *unit = unit_first;
    unsigned range = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, NEXT_UNIT(unit)) {
        while (n >= ranges[range].end)
            range++;
        if (ranges[range].type == PONTOON) {
            unit[UNIT_SLOT] = NEUTRAL_OWNER;
            unit[UNIT_OWNER] = 0;
        }
        unit[UNIT_FACING] = FACING_GONE;
        unit[UNIT_TYPE] = ranges[range].type;
    }
    int16_t players = num_players;
    for (int16_t player = 1; player <= players; player++) {
        for (unsigned i = 0; i < sizeof before / sizeof before[0]; i++)
            give_units(before[i].count, before[i].type, player);
        unit = unit_first;
        for (int16_t n = 1, turrets = 0; turrets < TURRETS_PER_ASTRONEF; n++, NEXT_UNIT(unit))
            if (unit[UNIT_TYPE] == TURRET && !unit[UNIT_OWNER]) {
                unit[UNIT_OWNER] = (uint8_t)player;
                unit[UNIT_SLOT] = (uint8_t)player;
                player_turrets[player][turrets++] = n;
            }
        for (unsigned i = 0; i < sizeof after / sizeof after[0]; i++)
            give_units(after[i].count, after[i].type, player);
    }
    unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, NEXT_UNIT(unit))
        if (unit[UNIT_TYPE] == ASTRONEF && unit[UNIT_OWNER])
            player_astronef[unit[UNIT_OWNER]] = n;
    trim_reserve(players);
}

/* the row deltas for a centre in column `col`: the odd or the even column's table, of the ring (within 3) or of the
 * near hexes (within 2) */
static const int8_t *ring_rows(int16_t col)
{
    return (col & 1) ? ring_row_deltas_odd : ring_row_deltas_even;
}

static const int8_t *near_rows(int16_t col)
{
    return (col & 1) ? near_row_deltas_odd : near_row_deltas_even;
}

/* $19188: unless the unit is stuck, every on-board hex at EXACTLY its range (2, 3 for a super tank or a tank
 * on a mountain) whose byte in the owner's ai_hex_scores is 2 loses the owner's bit in hex_flags */
void mark_fire_zone(const uint8_t *unit)
{
    if (unit[UNIT_FLAGS] & FLAG_STUCK)
        return;
    int16_t col = (int8_t)unit[UNIT_COL], row = (int8_t)unit[UNIT_ROW];
    int16_t range = unit_fire_range(unit, col, row);
    const int8_t *rows = ring_rows(col);
    uint8_t owner = unit[UNIT_OWNER];
    uint16_t keep = (uint16_t)~player_bit[owner];
    const uint8_t *scores = ai_hex_scores[owner];
    for (int16_t i = 0; i < RING_ENTRIES; i++) {
        int16_t hex_col = (int16_t)(col + ring_col_deltas[i]), hex_row = (int16_t)(row + rows[i]);
        if (!(uint16_t)hex_on_board(hex_col, hex_row) || ring_distances[i] != range)
            continue;
        int32_t hex = board_index(hex_col, hex_row);
        if (scores[hex] != SCORE_IN_RANGE)
            continue;
        hex_flags[hex] &= keep;
    }
}

/* the player's combat unit (not stuck) on the hex, or 0: an empty hex, an ore item, another player's unit */
static uint8_t *own_free_unit_on(int32_t hex, int16_t player)
{
    int16_t occupant = unit_map[hex];
    if (occupant == 0 || occupant >= ORE_FIRST)
        return 0;
    uint8_t *unit = unit_record_at(occupant);
    if (unit[UNIT_OWNER] != (uint16_t)player || (unit[UNIT_FLAGS] & FLAG_STUCK))
        return 0;
    return unit;
}

/* $18CE2: how many of the player's free combat units in the ring around (col, row) can reach it -- each by
 * its own range: 2, 3 for a super tank or a tank standing on a mountain. Two hexes are left out (the
 * callers' own units). */
int16_t hexes_in_range(int16_t col, int16_t row, int16_t skip_col, int16_t skip_row, int16_t skip2_col, int16_t skip2_row,
                       int16_t player)
{
    const int8_t *rows = ring_rows(col);
    int16_t count = 0;
    for (int16_t i = 0; i < RING_ENTRIES; i++) {
        int16_t hex_col = (int16_t)(col + ring_col_deltas[i]), hex_row = (int16_t)(row + rows[i]);
        if (!(uint16_t)hex_on_board(hex_col, hex_row) || (hex_col == skip_col && hex_row == skip_row)
            || (hex_col == skip2_col && hex_row == skip2_row))
            continue;
        const uint8_t *unit = own_free_unit_on(board_index(hex_col, hex_row), player);
        if (!unit)
            continue;
        uint8_t type = unit[UNIT_TYPE];
        if (type != TANK && type != SUPER_TANK && type != BOAT && type != TURRET)
            continue;
        if (ring_distances[i] <= unit_fire_range(unit, hex_col, hex_row))
            count++;
    }
    return count;
}

/* $18B0A: the map (a byte per hex) counts, for every hex, how many of the player's combat units -- not
 * destroyed or stuck, standing on their own hex -- can reach it: within 2 (the 19-entry table), within 3
 * for a super tank or a tank on a mountain (the 37-entry one), the unit's own hex left out */
void build_fire_coverage_map(int16_t player, uint8_t *map)
{
    crt_memset(map, BOARD_HEXES, 0);
    coverage_unit_limit = UNIT_COUNT;
    uint8_t *unit = unit_first;
    for (int16_t n = 1; n < coverage_unit_limit; n++, NEXT_UNIT(unit)) {
        if (unit[UNIT_OWNER] != (uint16_t)player || (unit[UNIT_FLAGS] & (FLAG_DESTROYED | FLAG_STUCK))
            || unit[UNIT_TYPE] > TURRET)
            continue;
        int16_t col = (int8_t)unit[UNIT_COL], row = (int8_t)unit[UNIT_ROW];
        if (unit_map[board_index(col, row)] != (uint16_t)n)
            continue;
        int far = unit_fire_range(unit, col, row) == FIRE_RANGE_FAR;
        const int8_t *cols = far ? ring_col_deltas : near_col_deltas;
        const int8_t *rows = far ? ring_rows(col) : near_rows(col);
        int16_t entries = far ? RING_ENTRIES : NEAR_ENTRIES;
        for (int16_t i = 0; i < entries; i++) {
            int16_t hex_col = (int16_t)(col + cols[i]), hex_row = (int16_t)(row + rows[i]);
            if ((hex_col == col && hex_row == row) || !(uint16_t)hex_on_board(hex_col, hex_row))
                continue;
            map[board_index(hex_col, hex_row)]++;
        }
    }
}

/* $189B2: every on-board hex's flags from the tide and its terrain class (a pontoon on sea, reef or mountain
 * class makes it land; an occupied hex gets HEX_OCCUPIED); then each player's fire coverage, and each
 * active player's bit on the hexes it covers at least twice */
void apply_tide_to_board(void)
{
    for (int32_t hex = 0; hex < BOARD_HEXES; hex++) {
        if (hex_flags[hex] == HEX_OFF_BOARD)
            continue;
        int16_t class = (int16_t)terrain_class(map_current[hex]);
        hex_flags[hex] = (uint16_t)tide_terrain_table[tide * TERRAIN_CLASS_COUNT + class];
        if (pontoon_map[hex] && (class == TERRAIN_SEA || class == TERRAIN_REEF || class == TERRAIN_MOUNTAIN))
            hex_flags[hex] = HEX_FLAGS_LAND;
        if (unit_map[hex])
            hex_flags[hex] |= HEX_OCCUPIED;
    }
    for (int16_t player = 1; player <= MAX_PLAYERS; player++)
        build_fire_coverage_map(player, ai_hex_scores[player]);
    for (int16_t player = 1; player <= MAX_PLAYERS; player++) {
        if (!player_active[player])
            continue;
        uint16_t bit = player_bit[player];
        const uint8_t *scores = ai_hex_scores[player];
        for (int32_t hex = 0; hex < BOARD_HEXES; hex++)
            if (hex_flags[hex] != HEX_OFF_BOARD && scores[hex] >= COVERED)
                hex_flags[hex] |= bit;
    }
}

/* the player's combat unit (type <= TURRET, unsigned), not stuck, on the neighbour (next_col, next_row) the scans
 * below are at, or 0 */
static uint8_t *adjacent_combat_unit(int16_t next_col, int16_t next_row, int16_t player)
{
    uint8_t *unit = own_free_unit_on(board_index(next_col, next_row), player);
    return unit && unit[UNIT_TYPE] <= TURRET ? unit : 0;
}

/* the neighbour in direction `dir` of (col, row) into (*next_col, *next_row) when it is on the board: 1, else 0 with
 * the previous neighbour left there (the pinned scans then test it AGAIN, as the original; the release skips it) */
static int step_if_on_board(int16_t col, int16_t row, int16_t dir, int16_t *next_col, int16_t *next_row)
{
    if (!(uint16_t)hex_step_on_board(col, row, dir))
        return 0;
    *next_col = col;
    *next_row = row;
    hex_neighbour(next_col, next_row, dir);
    return 1;
}

/* the release's fix (STATUS.md, "Known bugs fixed", 13): an off-board direction is skipped, test and all -- the
 * original tested the previous neighbour again, so one unit at the board's edge counted twice and a capture, which
 * needs two, went through with one. The pinned builds keep the re-test */
#ifdef FMP_PINNED
#define SKIP_OFF_BOARD(stepped) ((void)(stepped))
#else
#define SKIP_OFF_BOARD(stepped) if (!(stepped)) continue
#endif

/* $18F22: how many of the player's combat units (type <= TURRET, unsigned) that are not stuck stand next to
 * (col, row); *slot_out = the owner slot of the last. The pinned builds keep the original's off-board direction,
 * which tests the PREVIOUS neighbour again: it skips only the step, not the test (before any step it tests stack
 * garbage, which the C reads as (col, row); the cases start on a hex whose direction 0 is on the board). The release
 * skips it (SKIP_OFF_BOARD, bug 13). */
int16_t count_adjacent_combat_units(int16_t player, int16_t col, int16_t row, int16_t *slot_out)
{
    int16_t count = 0, next_col = col, next_row = row;
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        SKIP_OFF_BOARD(step_if_on_board(col, row, dir, &next_col, &next_row));
        const uint8_t *unit = adjacent_combat_unit(next_col, next_row, player);
        if (!unit)
            continue;
        count++;
        *slot_out = unit[UNIT_SLOT];
    }
    return count;
}

#define PAIR_LIST_MAX       (2 * HEX_DIRECTIONS)

/* $18FEC: count_adjacent_combat_units around (col, row) then (col2, row2), each unit counted once -- meant
 * to be. In the pinned builds the second pass's duplicate test compares list[dir], the entry at the DIRECTION's
 * index, with the unit (the original's bug), so a unit next to both hexes is mostly counted twice, and the off-board
 * re-test of the previous neighbour carries over from the first pass into the second; before any step the original
 * tests uninitialised stack, which (col, row) only stands in for -- the cases exclude those inputs. The release
 * compares each listed entry (bug E) and skips an off-board direction (bug 13). */
int16_t count_combat_units_next_to_pair(int16_t player, int16_t col, int16_t row, int16_t col2, int16_t row2,
                                        int16_t *slot_out)
{
    int16_t listed[PAIR_LIST_MAX] = {0}, count = 0, next_col = col, next_row = row;
    for (int pass = 0; pass < 2; pass++, col = col2, row = row2)
        for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
            SKIP_OFF_BOARD(step_if_on_board(col, row, dir, &next_col, &next_row));
            const uint8_t *unit = adjacent_combat_unit(next_col, next_row, player);
            if (!unit)
                continue;
            int16_t occupant = unit_map[board_index(next_col, next_row)];
            int seen = 0;
            for (int16_t i = 0; pass && i < count && !seen; i++)
#ifdef FMP_PINNED
                seen = listed[dir] == occupant;
#else
                seen = listed[i] == occupant;   /* a fix (STATUS.md, "Known bugs fixed", E): each listed unit */
#endif
            if (seen)
                continue;
            listed[count++] = occupant;
            *slot_out = unit[UNIT_SLOT];
        }
    return count;
}

/* $18532 (asm): one pixel into the back screen, each plane's bit set or cleared by the colour's bit for it.
 * The row and group offsets are words, as the original's adda.w adds them. */
void plot_pixel(int16_t x, int16_t y, int16_t colour)
{
    uint16_t *group = (uint16_t *)(screen_back + screen_row_offset(y) + (int16_t)((x >> 1) & ~(GROUP_BYTES - 1)));
    uint16_t bit = pixel_bits[x & (PIXEL_GROUP - 1)];
    colour &= COLOUR_MASK;
    for (int plane = 0; plane < PLANES; plane++)
        group[plane] = (uint16_t)((colour >> plane) & 1 ? group[plane] | bit : group[plane] & ~bit);
}
