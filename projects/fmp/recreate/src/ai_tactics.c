/* ai_tactics module helpers, verified against the original by test/test_catalog.py (gen_units.py). */
#include "machine.h"
#include "units.h"
#include "cargo.h"
#include "players.h"
#include "hex.h"
#include "pathfind.h"
#include "misc.h"
#include "tos.h"
#include "frame.h"
#include "ai_script.h"
#include "crt0.h"
#include "text.h"
#include "gfx.h"
#include "addrs.h"
#include "cargo.h"

/* $20EAA */
uint32_t unit_carries_ore(uint8_t *image, uint32_t unit)
{
    for (int slot = 0; slot < CARGO_SLOTS; slot++)
        if (image[unit + UNIT_CARGO + (uint32_t)slot] >= ORE_FIRST)
            return 1;
    return 0;
}

/* $20F72 */
int16_t count_ore_aboard(uint8_t *image, uint32_t unit)
{
    int16_t ore = 0;
    for (int slot = 0; slot < CARGO_SLOTS; slot++)
        if (image[unit + UNIT_CARGO + (uint32_t)slot] >= ORE_FIRST)
            ore++;
    return ore;
}

/* $23B5A: the first unit (1..84) of that owner and type, 0 if none */
int16_t find_unit_of_type(uint8_t *image, int16_t player, int16_t type)
{
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT)
        if (image[unit + UNIT_OWNER] == (uint16_t)player && image[unit + UNIT_TYPE] == (uint16_t)type)
            return n;
    return 0;
}

/* $22808 */
void spend_action_point(uint8_t *image)
{
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - 1));
    wr16(image + ACTION_POINTS_SPENT, (uint16_t)(be16(image + ACTION_POINTS_SPENT) + 1));
}

/* $20E06: the counters are cleared, then each of the player's units counts by type (types 0, 4, 8 and
 * anything from 10 up are not counted) */
void ai_count_units_by_type(uint8_t *image, int16_t player)
{
    static const uint32_t counter[] = {0, AI_TANKS, AI_SUPER_TANKS, AI_BOATS, 0, AI_CRABS, AI_BARGES, AI_LAYERS, 0,
                                       AI_ASTRONEFS};
    static const uint32_t cleared[] = {AI_BOATS, AI_LAYERS, AI_CRABS, AI_TANKS, AI_ASTRONEFS, AI_BARGES, AI_SUPER_TANKS};
    for (unsigned i = 0; i < sizeof cleared / sizeof cleared[0]; i++)
        wr16(image + cleared[i], 0);
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = image[unit + UNIT_TYPE];
        if (image[unit + UNIT_OWNER] != (uint16_t)player || type >= sizeof counter / sizeof counter[0] || !counter[type])
            continue;
        wr16(image + counter[type], (uint16_t)(be16(image + counter[type]) + 1));
    }
}

/* the take-off cost of player `player`'s astronef when the current player holds it, 4 - its turrets left
 * (TURRETS_PER_ASTRONEF + 1 - count_turrets_left); else 0 */
int16_t astronef_take_off_cost(uint8_t *image, int16_t player)
{
    uint32_t record = unit_record(image, (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)player * 2))));
    if (image[record + UNIT_OWNER] != be16(image + CURRENT_PLAYER))
        return 0;
    return (int16_t)(TURRETS_PER_ASTRONEF + 1 - count_turrets_left(image[record + UNIT_SLOT]));
}

/* $20F1A: astronef_take_off_cost summed over players 1 .. num_players - 1 (one short of ai_take_off_cost's
 * loop); unreferenced in the original */
int16_t sum_take_off_cost(uint8_t *image)
{
    int16_t sum = 0;
    for (int16_t player = 1; player < (int16_t)be16(image + NUM_PLAYERS); player++)
        sum = (int16_t)(sum + astronef_take_off_cost(image, player));
    return sum;
}

/* $215D4: turn 25 -- the take-off cost of the astronefs the current player holds, 4 - turrets left each */
void ai_take_off_cost(uint8_t *image)
{
    wr16(image + ACTION_POINTS_SPENT, 0);
    int16_t players = (int16_t)be16(image + NUM_PLAYERS);
    for (int16_t player = 1; player <= players; player++) {
        int16_t cost = astronef_take_off_cost(image, player);
        wr16(image + ACTION_POINTS_SPENT, (uint16_t)(be16(image + ACTION_POINTS_SPENT) + cost));
    }
}

/* $22228: hex_in_fire_range with the shooter at (col, row): range 2, 3 for a super tank or a tank on a
 * mountain (hex flag 4); the target's own hex is not in range */
uint32_t in_shot_range(uint8_t *image, uint32_t shooter, int16_t col, int16_t row, int16_t target_col, int16_t target_row)
{
    int16_t range = fire_range(image, shooter, col, row);
    int16_t distance = hex_distance(target_col, target_row, col, row);
    return distance != 0 && distance <= range;
}

/* $20EE4: the four cargo bytes add up to 0 */
uint32_t unit_empty(uint8_t *image, uint32_t unit)
{
    uint16_t sum = 0;
    for (int slot = 0; slot < CARGO_SLOTS; slot++)
        sum = (uint16_t)(sum + image[unit + UNIT_CARGO + (uint32_t)slot]);
    return sum == 0;
}

/* $2219E: the on-board hexes of the 37-entry ring table around (col, row), the centre left out; the list
 * ends with a -1 column word */
void hexes_within_3(uint8_t *image, int16_t col, int16_t row, uint32_t out)
{
    uint32_t rows = (col & 1) ? RING_ROW_DELTAS_ODD : RING_ROW_DELTAS_EVEN;
    for (int16_t i = 0; i < RING_ENTRIES; i++) {
        int16_t hex_col = (int16_t)(col + (int8_t)image[RING_COL_DELTAS + (uint32_t)i]);
        int16_t hex_row = (int16_t)(row + (int8_t)image[rows + (uint32_t)i]);
        if ((hex_col == col && hex_row == row) || !(uint16_t)hex_on_board(hex_col, hex_row))
            continue;
        wr16(image + out, (uint16_t)hex_col);
        wr16(image + out + 2, (uint16_t)hex_row);
        out += 4;
    }
    wr16(image + out, 0xffff);
}

/* $22762: the unit's worth as a target -- its type's value; a crab, barge or layer adds its cargo (5 per
 * ore item, the type value of a carried unit); a turret that is its astronef's last is worth 3000 */
int16_t ai_unit_value(uint8_t *image, uint32_t unit)
{
    uint32_t values = be32(image + AI_UNIT_VALUES_PTR), table = be32(image + UNIT_TABLE_PTR);
    uint8_t type = image[unit + UNIT_TYPE];
    int16_t value = (int16_t)be16(image + values + 2u * type);
    if (type == LAYER || type == BARGE || type == CRAB) {
        for (int slot = 0; slot < CARGO_SLOTS; slot++) {
            int16_t item = image[unit + UNIT_CARGO + (uint32_t)slot];
            if (!item)
                continue;
            if (item >= ORE_FIRST)
                value = (int16_t)(value + ORE_VALUE);
            else
                value = (int16_t)(value + be16(image + values + 2u * image[table + ((uint32_t)item << UNIT_RECORD_SHIFT)
                                                                              + UNIT_TYPE]));
        }
    } else if (type == TURRET && count_turrets_left(image[unit + UNIT_SLOT]) == 1) {
        value = LAST_TURRET_VALUE;
    }
    return value;
}

/* $23B9A: unless it is carried, the unit's hex is cleared and it is destroyed */
void sink_unit(uint8_t *image, int16_t unit_no)
{
    uint32_t unit = unit_record(image, unit_no);
    if (image[unit + UNIT_FLAGS] & FLAG_CARRIED)
        return;
    int32_t hex = (int32_t)(int8_t)image[unit + UNIT_COL] * BOARD_ROWS + (int8_t)image[unit + UNIT_ROW];
    image[be32(image + UNIT_MAP_PTR) + (uint32_t)hex] = 0;
    destroy_unit(unit_no);
}

/* one entry of the candidate lists: the unit and, with_hex, the hex it acts from (else only the column, -1) */
void add_candidate(uint8_t *image, int16_t index, uint32_t unit, int16_t col, int16_t row, int with_hex)
{
    wr32(image + (SHOOTER_UNITS + (uint32_t)((int32_t)index * 4)), unit);
    wr16(image + (CANDIDATE_COLS + (uint32_t)((int32_t)index * 2)), with_hex ? (uint16_t)col : OWN_HEX);
    if (with_hex)
        wr16(image + (CANDIDATE_ROWS + (uint32_t)((int32_t)index * 2)), (uint16_t)row);
}

/* the candidate a unit that is not aboard an astronef makes: a free unit from its own hex, a carried one from
 * its transporter's -- or none when that unit is stuck. Returns CANDIDATE_ABOARD for an astronef passenger
 * (the caller decides), else whether it added one. */
int candidate_unless_aboard(uint8_t *image, uint32_t unit, int16_t *entries)
{
    uint32_t mover = unit;
    if (image[unit + UNIT_FLAGS] & FLAG_CARRIED) {
        int16_t transporter = (int16_t)be16(image + unit + UNIT_TRANSPORTER);
        if (transporter >= ASTRONEF_FIRST && transporter < ASTRONEF_END)
            return CANDIDATE_ABOARD;
        mover = unit_record(image, transporter);
    }
    if (image[mover + UNIT_FLAGS] & FLAG_STUCK)
        return 0;
    if (mover == unit)
        add_candidate(image, (*entries)++, unit, 0, 0, 0);
    else
        add_candidate(image, (*entries)++, unit, (int8_t)image[mover + UNIT_COL], (int8_t)image[mover + UNIT_ROW], 1);
    return 1;
}

/* an astronef passenger's candidates: one per intact turret of its slot, from the turret's hex. Returns
 * whether there was one. */
int turret_candidates(uint8_t *image, uint32_t unit, int16_t *entries)
{
    uint8_t slot = image[unit + UNIT_SLOT];
    int any = 0;
    for (int16_t i = 0; i < TURRETS_PER_ASTRONEF; i++) {
        int16_t turret_no = (int16_t)be16(image + (PLAYER_TURRETS + (uint32_t)(slot * PLAYER_TURRET_STRIDE + i * 2)));
        uint32_t turret = unit_record(image, turret_no);
        if (image[turret + UNIT_FLAGS] & FLAG_DESTROYED)
            continue;
        any = 1;
        add_candidate(image, (*entries)++, unit, (int8_t)image[turret + UNIT_COL], (int8_t)image[turret + UNIT_ROW], 1);
    }
    return any;
}

/* $2229C: the player's units that can shoot this turn, into the candidate lists: tanks, super tanks and boats
 * that are not stuck; a carried one from its transporter's hex (unless the transporter is stuck); one aboard an
 * astronef once per intact turret of its own slot, at most two per type and slot; turrets too when asked.
 * *out_count = the entries; returns the shooters (an astronef passenger counts once, intact turret or not). */
int16_t ai_find_shooters(uint8_t *image, int16_t player, uint32_t out_count, int16_t with_turrets)
{
    uint8_t aboard[SHOOTER_GROUP_BYTES] = {0};           /* the original's 50-byte local, memset to 0 */
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    int16_t entries = 0, shooters = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = image[unit + UNIT_TYPE];
        if (type == TURRET) {
            if (with_turrets && image[unit + UNIT_OWNER] == (uint16_t)player && !(image[unit + UNIT_FLAGS] & FLAG_DESTROYED)) {
                add_candidate(image, entries++, unit, 0, 0, 0);
                shooters++;
            }
            continue;
        }
        if (type < TANK || type > BOAT || image[unit + UNIT_OWNER] != (uint16_t)player)
            continue;
        int added = candidate_unless_aboard(image, unit, &entries);
        if (added != CANDIDATE_ABOARD) {
            shooters += (int16_t)added;
            continue;
        }
        uint8_t *group = aboard + type * SHOOTER_GROUP_ROW + image[unit + UNIT_SLOT] * 2;  /* a big-endian word, like the original's */
        if ((int16_t)((group[0] << 8) | group[1]) >= SHOOTERS_PER_TURRET_GROUP)
            continue;
        if (turret_candidates(image, unit, &entries)) {
            uint16_t count = (uint16_t)(((group[0] << 8) | group[1]) + 1);
            group[0] = (uint8_t)(count >> 8);
            group[1] = (uint8_t)count;
        }
        shooters++;
    }
    wr16(image + out_count, (uint16_t)entries);
    return shooters;
}

static uint32_t hex_has_mountain(const uint8_t *image, int16_t col, int16_t row)
{
    uint32_t flags = be32(image + HEX_FLAGS_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row) * HEX_FLAG_BYTES;
    return image[flags + 1] & HEX_MOUNTAIN;
}

/* $22A3C: the unit number of a tank of the player on a mountain next to (col, row), else 0 */
int16_t has_adjacent_mountain_tank(uint8_t *image, int16_t col, int16_t row, int16_t player)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(&next_col, &next_row, dir);
        if (!hex_has_mountain(image, next_col, next_row))
            continue;
        int16_t occupant = image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)next_col * BOARD_ROWS + next_row)];
        if (occupant == 0 || occupant >= ORE_FIRST)
            continue;
        uint32_t unit = unit_record(image, occupant);
        if (image[unit + UNIT_OWNER] == (uint16_t)player && image[unit + UNIT_TYPE] == TANK)
            return occupant;
    }
    return 0;
}

/* $22AFA: the PENALTY rule -- every tank of the player on a mountain next to another such tank; with
 * `apply` its flags byte becomes FLAG_STUCK. Returns 1 when there was one. */
int16_t check_mountain_tanks(uint8_t *image, int16_t player, int16_t apply)
{
    int16_t found = 0;
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++) {
            int16_t occupant = image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)];
            if (occupant == 0 || occupant >= ORE_FIRST)
                continue;
            uint32_t unit = unit_record(image, occupant);
            if (image[unit + UNIT_TYPE] != TANK || image[unit + UNIT_OWNER] != (uint16_t)player
                || !hex_has_mountain(image, col, row) || !has_adjacent_mountain_tank(image, col, row, player))
                continue;
            if (apply)
                image[unit + UNIT_FLAGS] = FLAG_STUCK;
            found = 1;
        }
    return found;
}

/* $2162E: the move graph for each of the three movement classes (unit types 1..3's barred flags, the other
 * players' bits, HEX_OFF_BOARD | HEX_OCCUPIED) into the AI's graph pairs */
void ai_build_move_graphs(uint8_t *image)
{
    uint16_t others = be16(image + (OTHER_PLAYERS_BITS + (uint32_t)((int32_t)(int16_t)be16(image + CURRENT_PLAYER) * 2)));
    for (uint32_t class = 0; class < AI_MOVE_CLASSES; class++) {
        int16_t mask = (int16_t)(be16(image + TYPE_BARRED_HEX_FLAGS + 2u * (class + 1)) | others | HEX_OFF_BOARD | HEX_OCCUPIED);
        build_move_graph(mask, LEGACY_WORD(image, be32(image + AI_GRAPH_LIST_ENDS + 4u * class)),
                         LEGACY_WORD(image, be32(image + AI_GRAPH_NEIGHBOURS + 4u * class)));
    }
}

static const int16_t kind5_victim_types[] = {LAYER, SUPER_TANK, BARGE, BOAT, CRAB, TANK};   /* the first found sinks */

/* $23A2C: one turn in four (Random & 3 == 0): an active human player picked at random (player 0 when there is
 * none), half the time (Random bit 0 clear) its saved action points wiped, and its first unit of the first type
 * of kind5_victim_types it has sunk. With every pick from Random, the player loop repeats until one is valid. */
void ai_kind5_sink_human_unit(uint8_t *image)
{
    if (xbios_random() & KIND5_ONE_TURN_IN)
        return;
    int16_t humans = 0, player = 0;
    for (int16_t p = 1; p <= (int16_t)be16(image + NUM_PLAYERS); p++)
        if (!be16(image + PLAYER_KIND + 2u * (uint32_t)p) && be16(image + PLAYER_ACTIVE + 2u * (uint32_t)p))
            humans++;
    if (humans) {
        do
            player = (int16_t)((xbios_random() & KIND5_PLAYER_BITS) + 1);
        while (!be16(image + PLAYER_ACTIVE + 2u * (uint32_t)player) || be16(image + PLAYER_KIND + 2u * (uint32_t)player)
               || player > (int16_t)be16(image + NUM_PLAYERS));
    }
    if (!(xbios_random() & 1))
        wr16(image + SAVED_ACTION_POINTS + 2u * (uint32_t)player, 0);
    for (uint32_t i = 0; i < sizeof kind5_victim_types / sizeof kind5_victim_types[0]; i++) {
        int16_t unit_no = find_unit_of_type(image, player, kind5_victim_types[i]);
        if (unit_no) {
            sink_unit(image, unit_no);
            return;
        }
    }
}

/* shooter candidate n tried from its candidate hex (CANDIDATE_COLS / ROWS, low bytes) when it has one: its own
 * col and row saved in `own` first; nonzero when moved */
static int to_candidate_hex(uint8_t *image, uint32_t unit, int16_t n, uint8_t own[2])
{
    uint32_t from = 2u * (uint32_t)n;
    own[0] = image[unit + UNIT_COL], own[1] = image[unit + UNIT_ROW];
    if ((int16_t)be16(image + CANDIDATE_COLS + from) < 0)
        return 0;
    image[unit + UNIT_COL] = image[CANDIDATE_COLS + from + 1];
    image[unit + UNIT_ROW] = image[CANDIDATE_ROWS + from + 1];
    return 1;
}

static void back_from_candidate_hex(uint8_t *image, uint32_t unit, const uint8_t own[2])
{
    image[unit + UNIT_COL] = own[0], image[unit + UNIT_ROW] = own[1];
}

/* path_search from the unit's hex over its class's move graph of the set `ends` / `neighbours` (the addresses of its
 * pointer tables: AI_GRAPH_LIST_ENDS / NEIGHBOURS, or the _2 set), into the maps the two pointers hold */
static void search_from_unit(uint8_t *image, uint32_t unit, uint32_t cost_map_ptr, uint32_t from_map_ptr, uint32_t ends,
                             uint32_t neighbours)
{
    uint32_t class_slot = (uint32_t)((int32_t)(int16_t)(image[unit + UNIT_TYPE] - 1) * 4);
    int16_t start = (int16_t)((int8_t)image[unit + UNIT_COL] * BOARD_ROWS + (int8_t)image[unit + UNIT_ROW]);
    path_search(LEGACY_WORD(image, be32(image + cost_map_ptr)), LEGACY_WORD(image, be32(image + from_map_ptr)), start,
                LEGACY_WORD(image, be32(image + ends + class_slot)), LEGACY_WORD(image, be32(image + neighbours + class_slot)));
}

/* the word of a hex list entry's hex in a word-per-hex map */
static uint32_t entry_word(const uint8_t *image, uint32_t map, uint32_t entry)
{
    return map + (uint32_t)((int32_t)(int16_t)be16(image + entry) * COST_COLUMN_BYTES + (int32_t)(int16_t)be16(image + entry + 2) * 2);
}

/* $2374E: for each enemy astronef with no turret left, the hexes next to its turrets, and for each the
 * cheapest of the player's shooter candidates (ai_find_shooters, each tried from its candidate hex) to reach it;
 * a move within this turn's points marks a capture possible, and the cheapest goes into `plan`. No shooter at
 * all returns 0 straight away, whatever an earlier astronef found. */
int16_t ai_plan_astronef_capture(uint8_t *image, uint32_t plan)
{
    FRAME_ARRAY(hexes, TURRET_HEXES_BYTES);
    int16_t found = 0, best = COST_UNREACHED, player = (int16_t)be16(image + CURRENT_PLAYER);
    for (int16_t p = 1; p <= (int16_t)be16(image + NUM_PLAYERS); p++) {
        uint32_t astronef = unit_record(image, (int16_t)be16(image + PLAYER_ASTRONEF + 2u * (uint32_t)p));
        uint8_t owner = image[astronef + UNIT_OWNER], slot = image[astronef + UNIT_SLOT];
        if (!owner || owner == (uint16_t)player || count_turrets_left(slot))
            continue;
        int16_t shooters = ai_find_shooters(image, player, SHOOTER_COUNT, 0);
        wr16(image + SHOOTER_TOTAL, (uint16_t)shooters);
        if (shooters < 1)
            return 0;
        uint32_t cost_map = be32(image + PATH_COST_MAP_PTR), end = hexes;
        ai_build_move_graphs(image);
        for (uint32_t k = 0; k < TURRETS_PER_ASTRONEF; k++) {
            uint32_t entry = PLAYER_TURRETS + (uint32_t)slot * PLAYER_TURRET_STRIDE + 2 * k;
            uint32_t turret = unit_record(image, (int16_t)be16(image + entry));
            end = LEGACY_ADDRESS(collect_neighbour_hexes((int8_t)image[turret + UNIT_COL], (int8_t)image[turret + UNIT_ROW],
                                                         (int8_t)image[astronef + UNIT_COL], (int8_t)image[astronef + UNIT_ROW],
                                                         LEGACY_WORD(image, end)));
        }
        wr16(image + end, HEX_LIST_END);
        for (uint32_t hex = hexes; (int16_t)be16(image + hex) >= 0; hex += HEX_PAIR_BYTES)
            for (int16_t n = 0; n < (int16_t)be16(image + SHOOTER_COUNT); n++) {
                uint32_t unit = be32(image + SHOOTER_UNITS + 4u * (uint32_t)n);
                uint8_t own[2];
                int elsewhere = to_candidate_hex(image, unit, n, own);
                search_from_unit(image, unit, PATH_COST_MAP_PTR, PATH_FROM_MAP_PTR, AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS);
                int16_t col = (int8_t)image[unit + UNIT_COL], row = (int8_t)image[unit + UNIT_ROW];
                int16_t cost = (int16_t)be16(image + entry_word(image, cost_map, hex));
                if (cost <= (int16_t)(be16(image + ACTION_POINTS) - 1)) {
                    found = 1;
                    if (cost < best) {
                        best = cost;
                        wr16(image + plan + PLAN_SCORE, (uint16_t)cost);
                        wr32(image + plan + PLAN_UNIT, unit);
                        wr32(image + plan + PLAN_HEX, be32(image + hex));
                        wr16(image + plan + PLAN_TARGET, be16(image + PLAYER_ASTRONEF + 2u * (uint32_t)p));
                        wr16(image + plan + PLAN_FROM_COL, (uint16_t)col);
                        wr16(image + plan + PLAN_FROM_ROW, (uint16_t)row);
                    }
                }
                if (elsewhere)
                    back_from_candidate_hex(image, unit, own);
            }
    }
    return found;
}

/* the hex_flags bits a unit of `type` may not cross: its type's barred bits, the other players' zones, off-board
 * halves and occupied hexes */
static int16_t type_block_mask(const uint8_t *image, uint32_t type)
{
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
    return (int16_t)(be16(image + TYPE_BARRED_HEX_FLAGS + 2 * type) | be16(image + OTHER_PLAYERS_BITS + 2u * (uint32_t)player)
                     | HEX_OFF_BOARD | HEX_OCCUPIED);
}

/* a move class's blocking mask: its type's (class + 1) */
static int16_t class_block_mask(const uint8_t *image, uint32_t class)
{
    return type_block_mask(image, class + 1);
}

/* the set's move graphs (as search_from_unit's) of the three classes updated around two hexes, class by class
 * (the first hex first) */
static void graphs_around_pair(uint8_t *image, uint32_t ends, uint32_t neighbours, int16_t col_a, int16_t row_a, int16_t col_b,
                               int16_t row_b)
{
    for (uint32_t class = 0; class < 3; class++) {
        int16_t mask = class_block_mask(image, class);
        uint32_t list_end = be32(image + ends + 4 * class), slots = be32(image + neighbours + 4 * class);
        update_move_graph_around(col_a, row_a, mask, LEGACY_WORD(image, list_end), LEGACY_WORD(image, slots));
        update_move_graph_around(col_b, row_b, mask, LEGACY_WORD(image, list_end), LEGACY_WORD(image, slots));
    }
}

/* a unit record's number (ldiv_signed by the record size) */
static int16_t unit_number(const uint8_t *image, uint32_t unit)
{
    return (int16_t)((int32_t)(unit - be32(image + UNIT_TABLE_PTR)) / (1 << UNIT_RECORD_SHIFT));
}

static int tank_on_mountain(const uint8_t *image, uint32_t unit)
{
    return image[unit + UNIT_TYPE] == TANK && hex_has_mountain(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW]);
}

/* $22CDE: a capture of `target` by two shooter candidates (each tried from its candidate hex) on two of its
 * neighbour hexes: for each first unit and hex in reach (by PATH_COST_MAP_PTR's search, leaving 2 points) the
 * unit is put there for real -- the unit map, the occupied flags and the move graphs patched, all put back after
 * -- and each second unit searched (PATH_MAP_3_PTR) to each hex. Score: twice the target's worth plus both units'
 * (AI_TYPE_VALUES_PTR) less both moves; a tank on a mountain next to a tank target (or the first unit on a mountain
 * with the second's hex next to it and a mountain too) is a bonus point that costs a score point. Within the turn's
 * points and at least CAPTURE_BEST_SCORE, the pair goes into `plan` and the score becomes the best. 0 for a turret,
 * a pontoon or an astronef. */
int16_t ai_plan_capture(uint8_t *image, uint32_t target, uint32_t plan)
{
    FRAME_ARRAY(hexes, CAPTURE_HEXES_BYTES);
    int16_t found = 0, worth = (int16_t)(ai_unit_value(image, target) << 1);
    int target_on_mountain = tank_on_mountain(image, target);
    uint8_t type = image[target + UNIT_TYPE];
    if (type == TURRET || type == PONTOON || type == ASTRONEF)
        return 0;
    unit_neighbour_hexes(image + target, LEGACY_WORD(image, hexes), 0);
    for (int16_t n = 0; n < (int16_t)be16(image + SHOOTER_COUNT); n++) {
        uint32_t first = be32(image + SHOOTER_UNITS + 4u * (uint32_t)n);
        uint8_t first_own[2];
        int first_moved = to_candidate_hex(image, first, n, first_own);
        search_from_unit(image, first, PATH_COST_MAP_PTR, PATH_FROM_MAP_PTR, AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS);
        int16_t first_worth = (int16_t)be16(image + be32(image + AI_TYPE_VALUES_PTR) + 2u * image[first + UNIT_TYPE]);
        uint32_t first_costs = be32(image + PATH_COST_MAP_PTR);
        for (uint32_t hex1 = hexes; (int16_t)be16(image + hex1) >= 0; hex1 += HEX_PAIR_BYTES) {
            int16_t cost1 = (int16_t)be16(image + entry_word(image, first_costs, hex1));
            if ((!cost1 && first_moved) || cost1 > (int16_t)(be16(image + ACTION_POINTS) - 2))
                continue;
            int16_t col = (int8_t)image[first + UNIT_COL], row = (int8_t)image[first + UNIT_ROW];
            int16_t col1 = (int16_t)be16(image + hex1), row1 = (int16_t)be16(image + hex1 + 2);
            uint32_t on_map = be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row);
            uint32_t map1 = be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col1 * BOARD_ROWS + row1);
            uint32_t flags = be32(image + HEX_FLAGS_PTR) + (uint32_t)((int32_t)col * COST_COLUMN_BYTES + (int32_t)row * 2);
            uint32_t flags1 = entry_word(image, be32(image + HEX_FLAGS_PTR), hex1);
            uint8_t was_on_map = image[on_map];
            uint16_t was_flags = be16(image + flags), was_flags1 = be16(image + flags1);
            if (!(image[first + UNIT_FLAGS] & FLAG_CARRIED)) {
                image[on_map] = 0;
                image[flags + 1] &= (uint8_t)~HEX_OCCUPIED;
            }
            image[map1] = (uint8_t)unit_number(image, first);
            image[first + UNIT_COL] = image[hex1 + 1], image[first + UNIT_ROW] = image[hex1 + 3];
            image[flags1 + 1] |= HEX_OCCUPIED;
            int first_on_mountain = image[first + UNIT_TYPE] == TANK && (image[flags1 + 1] & HEX_MOUNTAIN);
            graphs_around_pair(image, AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS, col, row, col1, row1);
            for (int16_t m = 0; m < (int16_t)be16(image + SHOOTER_COUNT); m++) {
                uint32_t second = be32(image + SHOOTER_UNITS + 4u * (uint32_t)m);
                if (second == first)
                    continue;
                uint8_t second_own[2];
                int second_moved = to_candidate_hex(image, second, m, second_own);
                search_from_unit(image, second, PATH_MAP_3_PTR, PATH_MAP_4_PTR, AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS);
                int16_t second_worth = (int16_t)be16(image + be32(image + AI_TYPE_VALUES_PTR) + 2u * image[second + UNIT_TYPE]);
                uint32_t second_costs = be32(image + PATH_MAP_3_PTR);
                for (uint32_t hex2 = hexes; (int16_t)be16(image + hex2) >= 0; hex2 += HEX_PAIR_BYTES) {
                    int16_t cost2 = (int16_t)be16(image + entry_word(image, second_costs, hex2)), moves = (int16_t)(cost1 + cost2);
                    if ((!cost2 && second_moved) || moves > (int16_t)(be16(image + ACTION_POINTS) - 1))
                        continue;
                    int16_t bonus = 0, score = (int16_t)(worth + first_worth + second_worth - moves);
                    if (score < (int16_t)be16(image + CAPTURE_BEST_SCORE))
                        continue;
                    int16_t col2 = (int16_t)be16(image + hex2), row2 = (int16_t)be16(image + hex2 + 2);
                    if (target_on_mountain) {
                        if (first_on_mountain)
                            bonus++, score--;
                        if (tank_on_mountain(image, second))
                            bonus++, score--;
                    } else if (first_on_mountain && (int16_t)hexes_adjacent(col1, row1, col2, row2)
                               && (image[entry_word(image, be32(image + HEX_FLAGS_PTR), hex2) + 1] & HEX_MOUNTAIN)) {
                        bonus++, score--;
                    }
                    if ((int16_t)(moves + bonus) > (int16_t)(be16(image + ACTION_POINTS) - 1) || score < (int16_t)be16(image + CAPTURE_BEST_SCORE))
                        continue;
                    found = 1;
                    wr16(image + CAPTURE_BEST_SCORE, (uint16_t)score);
                    wr16(image + plan + PLAN_SCORE, (uint16_t)score);
                    wr32(image + plan + PLAN_UNIT, first);
                    wr32(image + plan + PLAN_UNIT2, second);
                    wr32(image + plan + PLAN_HEX, be32(image + hex1));
                    wr32(image + plan + PLAN_HEX2, be32(image + hex2));
                    wr16(image + plan + PLAN_TARGET, (uint16_t)unit_number(image, target));
                    wr16(image + plan + PLAN_FROM_COL, (uint16_t)col);
                    wr16(image + plan + PLAN_FROM_ROW, (uint16_t)row);
                    wr16(image + plan + PLAN_FROM2_COL, (uint16_t)(int8_t)image[second + UNIT_COL]);
                    wr16(image + plan + PLAN_FROM2_ROW, (uint16_t)(int8_t)image[second + UNIT_ROW]);
                    wr16(image + plan + PLAN_BONUS, (uint16_t)bonus);
                }
                if (second_moved)
                    back_from_candidate_hex(image, second, second_own);
            }
            image[first + UNIT_COL] = (uint8_t)col, image[first + UNIT_ROW] = (uint8_t)row;
            image[map1] = 0;
            image[on_map] = was_on_map;
            wr16(image + flags1, was_flags1);
            wr16(image + flags, was_flags);
            graphs_around_pair(image, AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS, col1, row1, col, row);
        }
        if (first_moved)
            back_from_candidate_hex(image, first, first_own);
    }
    return found;
}

#define NOT_FROM_HERE       INT32_MIN            /* shot_cost: a turret, from any hex but its own */

/* a shooter's move cost to a list entry's hex: by `costs` (its search), but a turret fires only from where it stands
 * -- cost 0 there, NOT_FROM_HERE elsewhere */
static int32_t shot_cost(const uint8_t *image, uint32_t unit, uint32_t costs, uint32_t entry)
{
    if (image[unit + UNIT_TYPE] != TURRET)
        return (int16_t)be16(image + entry_word(image, costs, entry));
    int at = (int8_t)image[unit + UNIT_COL] == (int16_t)be16(image + entry) && (int8_t)image[unit + UNIT_ROW] == (int16_t)be16(image + entry + 2);
    return at ? 0 : NOT_FROM_HERE;
}

/* $2176C: a shot at `target` by two shooter candidates with shots left (each tried from its candidate hex), from
 * two hexes within 3 of it that in_shot_range allows. As ai_plan_capture -- the first unit put on its hex for real
 * and all put back, the second searched (PATH_MAP_3_PTR), both within this turn's points less 2 -- but for a target
 * up to a turret the hex flags are first copied to FIRE_ZONE_FLAGS_PTR with its fire zone marked (mark_fire_zone),
 * and a second set of move graphs built on them, which the second search and the graph patches use (the first
 * search keeps the main set; the patches go into the copy). Score: the target's worth plus both units' less both
 * moves, less SHOT_SCORE_OFFSET; one bonus point (costing a score point, unless that leaves no point or no margin)
 * for two tanks on adjacent hexes, the second on a mountain. 0 for a pontoon or an astronef. */
int16_t ai_plan_shot_at(uint8_t *image, uint32_t target, uint32_t plan)
{
    FRAME_ARRAY(hexes, SHOT_HEXES_BYTES);
    int16_t found = 0, worth = ai_unit_value(image, target);
    uint32_t own_flags = be32(image + HEX_FLAGS_PTR), ends = AI_GRAPH_LIST_ENDS, neighbours = AI_GRAPH_NEIGHBOURS;
    uint8_t type = image[target + UNIT_TYPE];
    if (type == PONTOON || type == ASTRONEF)
        return 0;
    int fire_zone = type <= TURRET;
    if (fire_zone) {
        crt_memmove(image + be32(image + HEX_FLAGS_PTR), image + be32(image + FIRE_ZONE_FLAGS_PTR), BOARD_HEXES * HEX_FLAG_BYTES);
        wr32(image + HEX_FLAGS_PTR, be32(image + FIRE_ZONE_FLAGS_PTR));
        mark_fire_zone(image + target);
        for (uint32_t class = 0; class < 3; class++)
            build_move_graph(class_block_mask(image, class), LEGACY_WORD(image, be32(image + AI_GRAPH_LIST_ENDS_2 + 4 * class)),
                             LEGACY_WORD(image, be32(image + AI_GRAPH_NEIGHBOURS_2 + 4 * class)));
        ends = AI_GRAPH_LIST_ENDS_2, neighbours = AI_GRAPH_NEIGHBOURS_2;
        wr32(image + HEX_FLAGS_PTR, own_flags);
    }
    int16_t target_col = (int8_t)image[target + UNIT_COL], target_row = (int8_t)image[target + UNIT_ROW];
    hexes_within_3(image, target_col, target_row, hexes);
    for (int16_t n = 0; n < (int16_t)be16(image + SHOOTER_COUNT); n++) {
        uint32_t first = be32(image + SHOOTER_UNITS + 4u * (uint32_t)n);
        if (!image[first + UNIT_SHOTS])
            continue;
        uint8_t first_own[2];
        int first_moved = to_candidate_hex(image, first, n, first_own);
        if (image[first + UNIT_TYPE] != TURRET)
            search_from_unit(image, first, PATH_COST_MAP_PTR, PATH_FROM_MAP_PTR, AI_GRAPH_LIST_ENDS, AI_GRAPH_NEIGHBOURS);
        uint32_t first_costs = be32(image + PATH_COST_MAP_PTR);
        int16_t first_worth = (int16_t)be16(image + be32(image + AI_TYPE_VALUES_PTR) + 2u * image[first + UNIT_TYPE]);
        for (uint32_t hex1 = hexes; (int16_t)be16(image + hex1) >= 0; hex1 += HEX_PAIR_BYTES) {
            int32_t cost1 = shot_cost(image, first, first_costs, hex1);
            if (cost1 == NOT_FROM_HERE || (!cost1 && first_moved) || cost1 > (int16_t)(be16(image + ACTION_POINTS) - 2))
                continue;
            int16_t col1 = (int16_t)be16(image + hex1), row1 = (int16_t)be16(image + hex1 + 2);
            if (!(int16_t)in_shot_range(image, first, col1, row1, target_col, target_row))
                continue;
            if (fire_zone)
                wr32(image + HEX_FLAGS_PTR, be32(image + FIRE_ZONE_FLAGS_PTR));
            int16_t col = (int8_t)image[first + UNIT_COL], row = (int8_t)image[first + UNIT_ROW];
            uint32_t on_map = be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row);
            uint32_t map1 = be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col1 * BOARD_ROWS + row1);
            uint32_t flags = be32(image + HEX_FLAGS_PTR) + (uint32_t)((int32_t)col * COST_COLUMN_BYTES + (int32_t)row * 2);
            uint32_t flags1 = entry_word(image, be32(image + HEX_FLAGS_PTR), hex1);
            uint8_t was_on_map = image[on_map];
            uint16_t was_flags = be16(image + flags), was_flags1 = be16(image + flags1);
            if (!(image[first + UNIT_FLAGS] & FLAG_CARRIED)) {
                image[on_map] = 0;
                image[flags + 1] &= (uint8_t)~HEX_OCCUPIED;
            }
            image[map1] = (uint8_t)unit_number(image, first);
            image[flags1 + 1] |= HEX_OCCUPIED;
            image[first + UNIT_COL] = image[hex1 + 1], image[first + UNIT_ROW] = image[hex1 + 3];
            int first_on_mountain = image[first + UNIT_TYPE] == TANK && (image[flags1 + 1] & HEX_MOUNTAIN);
            graphs_around_pair(image, ends, neighbours, col, row, col1, row1);
            for (int16_t m = 0; m < (int16_t)be16(image + SHOOTER_COUNT); m++) {
                uint32_t second = be32(image + SHOOTER_UNITS + 4u * (uint32_t)m);
                if (second == first || !image[second + UNIT_SHOTS])
                    continue;
                uint8_t second_own[2];
                int second_moved = to_candidate_hex(image, second, m, second_own);
                if (image[second + UNIT_TYPE] != TURRET)
                    search_from_unit(image, second, PATH_MAP_3_PTR, PATH_MAP_4_PTR, ends, neighbours);
                int16_t second_worth = (int16_t)be16(image + be32(image + AI_TYPE_VALUES_PTR) + 2u * image[second + UNIT_TYPE]);
                uint32_t second_costs = be32(image + PATH_MAP_3_PTR);
                for (uint32_t hex2 = hexes; (int16_t)be16(image + hex2) >= 0; hex2 += HEX_PAIR_BYTES) {
                    int32_t cost2 = shot_cost(image, second, second_costs, hex2);
                    if (cost2 == NOT_FROM_HERE || (!cost2 && second_moved))
                        continue;
                    int16_t moves = (int16_t)(cost1 + cost2), col2 = (int16_t)be16(image + hex2), row2 = (int16_t)be16(image + hex2 + 2);
                    if (moves > (int16_t)(be16(image + ACTION_POINTS) - 2) || !(int16_t)in_shot_range(image, second, col2, row2, target_col, target_row))
                        continue;
                    int16_t bonus = 0, score = (int16_t)(worth + first_worth + second_worth - moves - SHOT_SCORE_OFFSET);
                    if (score < (int16_t)be16(image + SHOT_BEST_SCORE))
                        continue;
                    if (first_on_mountain && image[second + UNIT_TYPE] == TANK && (int16_t)hexes_adjacent(col1, row1, col2, row2)
                        && (image[entry_word(image, be32(image + HEX_FLAGS_PTR), hex2) + 1] & HEX_MOUNTAIN)) {
                        if (moves == (int16_t)(be16(image + ACTION_POINTS) - 2) || score == (int16_t)be16(image + SHOT_BEST_SCORE))
                            continue;
                        score--, bonus = 1;
                    }
                    found = 1;
                    wr16(image + SHOT_BEST_SCORE, (uint16_t)score);
                    wr16(image + plan + PLAN_SCORE, (uint16_t)score);
                    wr32(image + plan + PLAN_UNIT, first);
                    wr32(image + plan + PLAN_UNIT2, second);
                    wr32(image + plan + PLAN_HEX, be32(image + hex1));
                    wr32(image + plan + PLAN_HEX2, be32(image + hex2));
                    wr16(image + plan + PLAN_TARGET, (uint16_t)unit_number(image, target));
                    wr16(image + plan + PLAN_FROM_COL, (uint16_t)col);
                    wr16(image + plan + PLAN_FROM_ROW, (uint16_t)row);
                    wr16(image + plan + PLAN_FROM2_COL, (uint16_t)(int8_t)image[second + UNIT_COL]);
                    wr16(image + plan + PLAN_FROM2_ROW, (uint16_t)(int8_t)image[second + UNIT_ROW]);
                    wr16(image + plan + PLAN_BONUS, (uint16_t)bonus);
                }
                if (second_moved)
                    back_from_candidate_hex(image, second, second_own);
            }
            image[first + UNIT_COL] = (uint8_t)col, image[first + UNIT_ROW] = (uint8_t)row;
            image[map1] = 0;
            image[on_map] = was_on_map;
            wr16(image + flags1, was_flags1);
            wr16(image + flags, was_flags);
            graphs_around_pair(image, ends, neighbours, col1, row1, col, row);
            if (fire_zone)
                wr32(image + HEX_FLAGS_PTR, own_flags);
        }
        if (first_moved)
            back_from_candidate_hex(image, first, first_own);
    }
    return found;
}

/* a unit the current player may plan against: an enemy's (owned, not ours, not allied), not carried, not an
 * astronef or a pontoon -- the filter ai_try_attack and ai_try_capture share */
static int enemy_target(const uint8_t *image, uint32_t unit, int16_t player)
{
    uint8_t owner = image[unit + UNIT_OWNER], type = image[unit + UNIT_TYPE];
    return owner && owner != (uint16_t)player && !(image[unit + UNIT_FLAGS] & FLAG_CARRIED) && type != ASTRONEF
           && type != PONTOON
           && !be16(image + (ALLIANCE_MATRIX + (uint32_t)((int32_t)player * ALLIANCE_ROW_BYTES) + 2u * owner));
}

/* $21696: a shot plan (SHOT_PLAN) against the best enemy unit -- at least two shooters (turrets included) and
 * two action points; every target but a destroyed turret, through ai_plan_shot_at with the move graphs built
 * and SHOT_BEST_SCORE started low. 1 when a plan was made. */
int16_t ai_try_attack(uint8_t *image)
{
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER), found = 0;
    wr16(image + SHOOTER_TOTAL, (uint16_t)ai_find_shooters(image, player, SHOOTER_COUNT, 1));
    if ((int16_t)be16(image + SHOOTER_TOTAL) < 2 || (int16_t)be16(image + ACTION_POINTS) < SHOT_ACTION_POINTS)
        return 0;
    ai_build_move_graphs(image);
    wr16(image + SHOT_BEST_SCORE, PLAN_SCORE_LOW);
    wr16(image + SHOT_PLAN + PLAN_BONUS, 0);
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (!enemy_target(image, unit, player)
            || (image[unit + UNIT_TYPE] == TURRET && (image[unit + UNIT_FLAGS] & FLAG_DESTROYED)))
            continue;
        if (ai_plan_shot_at(image, unit, SHOT_PLAN))
            found = 1;
    }
    return found;
}

/* $22BAC: a capture plan (CAPTURE_PLAN) of the best enemy unit -- at least two shooters (no turrets); never a
 * turret, and only a unit whose hex (and a barge's second hex) bears none of the other players' bits, through
 * ai_plan_capture with the move graphs built and CAPTURE_BEST_SCORE started low. 1 when a plan was made. */
int16_t ai_try_capture(uint8_t *image)
{
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER), found = 0;
    wr16(image + SHOOTER_TOTAL, (uint16_t)ai_find_shooters(image, player, SHOOTER_COUNT, 0));
    if ((int16_t)be16(image + SHOOTER_TOTAL) < 2)
        return 0;
    ai_build_move_graphs(image);
    wr16(image + CAPTURE_BEST_SCORE, PLAN_SCORE_LOW);
    wr16(image + CAPTURE_PLAN + PLAN_BONUS, 0);
    int16_t others = (int16_t)be16(image + (OTHER_PLAYERS_BITS + (uint32_t)((int32_t)player * 2)));
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = image[unit + UNIT_TYPE];
        if (!enemy_target(image, unit, player) || type == TURRET)
            continue;
        if (type == BARGE && !(int16_t)hex_flags_clear((int8_t)image[unit + UNIT_COL2], (int8_t)image[unit + UNIT_ROW2], others))
            continue;
        if (!(int16_t)hex_flags_clear((int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW], others))
            continue;
        if (ai_plan_capture(image, unit, CAPTURE_PLAN))
            found = 1;
    }
    return found;
}

/* ---- the plan executors: a unit moved along its shortest path, then the planned action ---- */

#define HEX_FLAGS_BYTES     (BOARD_HEXES * 2)    /* the hex_flags map: a word per hex */
#define ROUTE_NEIGHBOURS    16000                /* the route's move graph on the back screen: list ends at its base, neighbours this far on */

/* the route from hex `start` to hex `target` traced into PATH_COLS / PATH_ROWS (as far as the action points go,
 * PATH_STEPS): the move graph built on the back screen, searched into PATH_MAP_3 (cost) / PATH_MAP_4 (from) */
static void trace_route(uint8_t *image, int16_t mask, int16_t start, int16_t target)
{
    uint32_t graph = be32(image + SCREEN_BACK_PTR);
    build_move_graph(mask, LEGACY_WORD(image, graph), LEGACY_WORD(image, graph + ROUTE_NEIGHBOURS));
    uint32_t cost_map = be32(image + PATH_MAP_3_PTR), from_map = be32(image + PATH_MAP_4_PTR);
    path_search(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, from_map), start, LEGACY_WORD(image, graph), LEGACY_WORD(image, graph + ROUTE_NEIGHBOURS));
    trace_path(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, from_map), target, image + PATH_COLS, image + PATH_ROWS, (int16_t)be16(image + ACTION_POINTS));
}

static int16_t hex_number(int16_t col, int16_t row)
{
    return (int16_t)(col * BOARD_ROWS + row);
}

/* the hex flags overlaid with `enemy`'s fire zone when it can shoot (a tank, super tank, boat or turret): copied to
 * FIRE_ZONE_FLAGS, which HEX_FLAGS then points at, and marked (mark_fire_zone). A second call copies the overlay
 * onto itself -- HEX_FLAGS already points there -- and marks it again, as the original does */
static void overlay_fire_zone(uint8_t *image, uint32_t enemy)
{
    if (!enemy || image[enemy + UNIT_TYPE] > TURRET)
        return;
    crt_memmove(image + be32(image + HEX_FLAGS_PTR), image + be32(image + FIRE_ZONE_FLAGS_PTR), HEX_FLAGS_BYTES);
    wr32(image + HEX_FLAGS_PTR, be32(image + FIRE_ZONE_FLAGS_PTR));
    mark_fire_zone(image + enemy);
}

/* the unit routed from (from_col, from_row) to (to_col, to_row) and moved there (AI_ACT_MOVE); a carried unit is
 * first unloaded onto the route's first step (AI_ACT_UNLOAD) and routed again from where it now stands. `enemy`
 * (0 for none) overlays its fire zone before each route */
static void route_and_move(uint8_t *image, uint32_t unit, uint32_t enemy, int16_t from_col, int16_t from_row, int16_t to_col,
                           int16_t to_row)
{
    overlay_fire_zone(image, enemy);
    int16_t mask = type_block_mask(image, image[unit + UNIT_TYPE]);
    trace_route(image, mask, hex_number(from_col, from_row), hex_number(to_col, to_row));
    if (image[unit + UNIT_FLAGS] & FLAG_CARRIED) {
        const uint16_t unload[] = {be16(image + unit + UNIT_TRANSPORTER), (uint16_t)unit_number(image, unit), image[PATH_COLS + 1],
                                   image[PATH_ROWS + 1]};
        ai_run_action(AI_ACT_UNLOAD, unload);
        overlay_fire_zone(image, enemy);
        trace_route(image, mask, hex_number((int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW]), hex_number(to_col, to_row));
    }
    const uint16_t move[] = {(uint16_t)unit_number(image, unit), be16(image + PATH_STEPS), (uint16_t)(PATH_COLS >> 16), (uint16_t)PATH_COLS,
                             (uint16_t)(PATH_ROWS >> 16), (uint16_t)PATH_ROWS};
    ai_run_action(AI_ACT_MOVE, move);
}

/* $235C8 */
void ai_move_unit_to(uint8_t *image, uint32_t unit, int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row)
{
    route_and_move(image, unit, 0, from_col, from_row, to_col, to_row);
}

/* $22566: ai_move_unit_to around `enemy`'s fire zone (when it can shoot), the hex flags put back after and the tide
 * redrawn */
void ai_move_avoiding_fire(uint8_t *image, uint32_t unit, uint32_t enemy, int16_t from_col, int16_t from_row, int16_t to_col,
                           int16_t to_row)
{
    uint32_t flags = be32(image + HEX_FLAGS_PTR);
    route_and_move(image, unit, enemy, from_col, from_row, to_col, to_row);
    wr32(image + HEX_FLAGS_PTR, flags);
    apply_tide_to_board();
}

/* the plan's (first or second) unit moved from its set-out hex to its planned hex */
static void plan_move(uint8_t *image, uint32_t plan, uint32_t unit_field, uint32_t hex_field, uint32_t from_field)
{
    ai_move_unit_to(image, be32(image + plan + unit_field), (int16_t)be16(image + plan + from_field), (int16_t)be16(image + plan + from_field + 2),
                    (int16_t)be16(image + plan + hex_field), (int16_t)be16(image + plan + hex_field + 2));
}

/* the plan's leftover points spent one by one (PLAN_BONUS times; the word counted down to -1) */
static void spend_plan_points(uint8_t *image, uint32_t plan)
{
    for (;;) {
        uint16_t left = be16(image + plan + PLAN_BONUS);
        wr16(image + plan + PLAN_BONUS, (uint16_t)(left - 1));
        if (!left)
            return;
        spend_action_point(image);
    }
}

/* $21454: the plan's unit moved next to its astronef (PLAN_TARGET), which takes it aboard (AI_ACT_LOAD) */
void ai_exec_board_astronef(uint8_t *image, uint32_t plan)
{
    plan_move(image, plan, PLAN_UNIT, PLAN_HEX, PLAN_FROM_COL);
    const uint16_t load[] = {be16(image + plan + PLAN_TARGET), be16(image + plan + PLAN_HEX), be16(image + plan + PLAN_HEX + 2)};
    ai_run_action(AI_ACT_LOAD, load);
}

/* $224B6: a shot plan carried out: the first shooter moved into place, the second around the target's fire zone,
 * both fire at the target (AI_ACT_FIRE), then the plan's leftover points spent */
void ai_exec_fire(uint8_t *image, uint32_t plan)
{
    uint32_t target = unit_record(image, (int16_t)be16(image + plan + PLAN_TARGET));
    plan_move(image, plan, PLAN_UNIT, PLAN_HEX, PLAN_FROM_COL);
    ai_move_avoiding_fire(image, be32(image + plan + PLAN_UNIT2), target, (int16_t)be16(image + plan + PLAN_FROM2_COL),
                          (int16_t)be16(image + plan + PLAN_FROM2_ROW), (int16_t)be16(image + plan + PLAN_HEX2),
                          (int16_t)be16(image + plan + PLAN_HEX2 + 2));
    const uint16_t fire[] = {(uint16_t)(int8_t)image[target + UNIT_COL], (uint16_t)(int8_t)image[target + UNIT_ROW],
                             (uint16_t)unit_number(image, be32(image + plan + PLAN_UNIT)),
                             (uint16_t)unit_number(image, be32(image + plan + PLAN_UNIT2))};
    ai_run_action(AI_ACT_FIRE, fire);
    spend_plan_points(image, plan);
}

/* $23550: a capture plan carried out: both units moved into place, the target taken over by the current player
 * (AI_ACT_TAKE_OVER, in the first unit's slot), then the plan's leftover points spent */
void ai_exec_capture(uint8_t *image, uint32_t plan)
{
    plan_move(image, plan, PLAN_UNIT, PLAN_HEX, PLAN_FROM_COL);
    plan_move(image, plan, PLAN_UNIT2, PLAN_HEX2, PLAN_FROM2_COL);
    const uint16_t take_over[] = {be16(image + plan + PLAN_TARGET), be16(image + CURRENT_PLAYER),
                                  image[be32(image + plan + PLAN_UNIT) + UNIT_SLOT]};
    ai_run_action(AI_ACT_TAKE_OVER, take_over);
    spend_plan_points(image, plan);
}

/* $239C8: an astronef capture plan carried out: the unit moved into place, then AI_ACT_CAPTURE_ASTRONEF naming the
 * plan's unit as the astronef, the current player as the new owner and the target's slot as the loser */
void ai_exec_astronef_capture(uint8_t *image, uint32_t plan)
{
    plan_move(image, plan, PLAN_UNIT, PLAN_HEX, PLAN_FROM_COL);
    const uint16_t capture[] = {(uint16_t)unit_number(image, be32(image + plan + PLAN_UNIT)), be16(image + CURRENT_PLAYER),
                                image[unit_record(image, (int16_t)be16(image + plan + PLAN_TARGET)) + UNIT_SLOT]};
    ai_run_action(AI_ACT_CAPTURE_ASTRONEF, capture);
}

/* ---- the AI's single steps: a tank stepping aside off a mountain pair, stranded units walking free, ore loaded ---- */

#define ASTRONEF_RING_BYTES 80                   /* ai_astronefs_load_ore's frame: unit_neighbour_hexes' {col, row} words */

/* the unit stepped one hex, from its own to (col, row) (AI_ACT_MOVE along PATH_COLS / PATH_ROWS' first two bytes) */
static void step_unit_to(uint8_t *image, uint32_t unit, int16_t unit_no, int16_t col, int16_t row)
{
    image[PATH_COLS] = image[unit + UNIT_COL];
    image[PATH_COLS + 1] = (uint8_t)col;
    image[PATH_ROWS] = image[unit + UNIT_ROW];
    image[PATH_ROWS + 1] = (uint8_t)row;
    const uint16_t move[] = {(uint16_t)unit_no, 1, (uint16_t)(PATH_COLS >> 16), (uint16_t)PATH_COLS, (uint16_t)(PATH_ROWS >> 16),
                             (uint16_t)PATH_ROWS};
    ai_run_action(AI_ACT_MOVE, move);
}

/* $228CC: the unit steps to its first neighbour (direction 0 up) that is on the board, open to it (its type's barred
 * bits, the other players' zones, off-board halves, occupied) and not a mountain next to another of the player's
 * mountain tanks -- asked with the unit's own hex emptied on the unit map. 1 if it stepped */
int16_t ai_step_aside(uint8_t *image, uint32_t unit)
{
    int16_t col = (int8_t)image[unit + UNIT_COL], row = (int8_t)image[unit + UNIT_ROW];
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!hex_step_on_board(col, row, dir))
            continue;
        FRAME_ARRAY(to, HEX_PAIR_BYTES);         /* the step's col and row words, as hex_step writes them */
        wr16(image + to, (uint16_t)col);
        wr16(image + to + 2, (uint16_t)row);
        hex_step(LEGACY_WORD(image, to), LEGACY_WORD(image, to + 2), dir);
        int16_t to_col = (int16_t)be16(image + to), to_row = (int16_t)be16(image + to + 2);
        if (!hex_flags_clear(to_col, to_row, type_block_mask(image, image[unit + UNIT_TYPE])))
            continue;
        uint8_t *own = image + be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row);
        uint8_t occupant = *own;
        *own = 0;
        int lands_by_mountain_tank = hex_has_mountain(image, to_col, to_row)
            && has_adjacent_mountain_tank(image, to_col, to_row, (int16_t)be16(image + CURRENT_PLAYER));
        *own = occupant;
        if (lands_by_mountain_tank)
            continue;
        step_unit_to(image, unit, unit_number(image, unit), to_col, to_row);
        return 1;
    }
    return 0;
}

/* $22818: while action points last (computer_view_update first, each round): the first of the player's tanks on a
 * mountain next to another of its mountain tanks -- that one steps aside, else this one; a step starts the search
 * again. Ends when no pair is found or neither could step */
void ai_split_mountain_tanks(uint8_t *image)
{
    int16_t player;
restart:
    computer_view_update();
    if ((int16_t)be16(image + ACTION_POINTS) <= 0)
        return;
    player = (int16_t)be16(image + CURRENT_PLAYER);
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (image[unit + UNIT_OWNER] != (uint16_t)player || image[unit + UNIT_TYPE] != TANK)
            continue;
        int16_t col = (int8_t)image[unit + UNIT_COL], row = (int8_t)image[unit + UNIT_ROW];
        if (!hex_has_mountain(image, col, row))
            continue;
        int16_t neighbour = has_adjacent_mountain_tank(image, col, row, player);
        if (!neighbour)
            continue;
        if (ai_step_aside(image, unit_record(image, neighbour)) || ai_step_aside(image, unit))
            goto restart;
    }
}

/* $214F6: each astronef of the players (PLAYER_ASTRONEF 1..NUM_PLAYERS) the current player owns loads the ore on the
 * hexes around it (unit_neighbour_hexes, all) whose flags let ore through (the other players' zones, ORE_BLOCKING_FLAGS
 * -- a tank's barred bits): AI_ACT_LOAD, then computer_view_update; 0 as soon as the points are spent, else 1 if any
 * was loaded */
int16_t ai_astronefs_load_ore(uint8_t *image)
{
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
    int16_t mask = (int16_t)(be16(image + OTHER_PLAYERS_BITS + 2u * (uint32_t)player) | be16(image + ORE_BLOCKING_FLAGS));
    int16_t loaded = 0;
    for (int16_t p = 1; p <= (int16_t)be16(image + NUM_PLAYERS); p++) {
        uint16_t astronef_no = be16(image + PLAYER_ASTRONEF + 2u * (uint32_t)p);
        uint32_t astronef = unit_record(image, (int16_t)astronef_no);
        if (image[astronef + UNIT_OWNER] != (uint16_t)be16(image + CURRENT_PLAYER))
            continue;
        FRAME_ARRAY(ring, ASTRONEF_RING_BYTES);
        unit_neighbour_hexes(image + astronef, LEGACY_WORD(image, ring), 1);
        for (uint32_t hex = ring; (int16_t)be16(image + hex) >= 0; hex += HEX_PAIR_BYTES) {
            int16_t col = (int16_t)be16(image + hex), row = (int16_t)be16(image + hex + 2);
            if (image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)] < ORE_FIRST
                || !hex_flags_clear(col, row, mask))
                continue;
            loaded = 1;
            const uint16_t load[] = {be16(image + PLAYER_ASTRONEF + 2u * (uint32_t)p), (uint16_t)col, (uint16_t)row};
            ai_run_action(AI_ACT_LOAD, load);
            computer_view_update();
            if (!be16(image + ACTION_POINTS))
                return 0;
        }
    }
    return loaded;
}

/* $20ACC: while action points last, each of the player's stuck units (FLAG_STUCK; not an astronef or a turret)
 * standing on its unit-map hex, whose terrain suits it but which lies in another player's zone, steps to its first
 * neighbour on the board open to it; then the tide is redrawn and the stuck flags recomputed */
void ai_free_stranded(uint8_t *image)
{
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT && (int16_t)be16(image + ACTION_POINTS) > 0;
         unit_no++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = image[unit + UNIT_TYPE];
        int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
        if (image[unit + UNIT_OWNER] != (uint16_t)player || type == ASTRONEF || type == TURRET || !(image[unit + UNIT_FLAGS] & FLAG_STUCK))
            continue;
        int16_t col = (int8_t)image[unit + UNIT_COL], row = (int8_t)image[unit + UNIT_ROW];
        if (image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)] != (uint16_t)unit_no
            || !hex_flags_clear(col, row, (int16_t)be16(image + TYPE_BARRED_HEX_FLAGS + 2u * type))
            || hex_flags_clear(col, row, (int16_t)be16(image + OTHER_PLAYERS_BITS + 2u * (uint32_t)player)))
            continue;
        for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
            if (!hex_step_on_board(col, row, dir))
                continue;
            FRAME_ARRAY(to, HEX_PAIR_BYTES);
            wr16(image + to, (uint16_t)col);
            wr16(image + to + 2, (uint16_t)row);
            hex_step(LEGACY_WORD(image, to), LEGACY_WORD(image, to + 2), dir);
            int16_t to_col = (int16_t)be16(image + to), to_row = (int16_t)be16(image + to + 2);
            if (hex_flags_clear(to_col, to_row, type_block_mask(image, type))) {
                step_unit_to(image, unit, unit_no, to_col, to_row);
                break;
            }
        }
    }
    apply_tide_to_board();
    update_unit_stuck_flags((int16_t)be16(image + CURRENT_PLAYER));
}

/* ---- the units gathering at the astronefs before take-off ---- */

#define MOVE_CLASS_OF_TYPE  FMP_ADDR(0x29e4au)   /* word per unit type: its movement class (the AI's graph set) */
#define ASTRONEF_HEXES_BYTES 192                 /* ai_return_to_astronefs' frame: the hexes around the astronefs */
#define ASTRONEF_OF_HEX_BYTES 96                 /* ...and the astronef of each (a word per hex) */
#define PLAN_BYTES          30                   /* a plan record (PLAN_* fields), in its caller's frame */
#define CLOSE_IN_WORST      (-2)                 /* mode 1 moves a unit only when its best score is below this */
#define ORE_CARRIERS(type)  ((type) == BARGE || (type) == CRAB || (type) == LAYER)

/* the word of (col, row) in a word-per-hex map */
static int16_t map_word(const uint8_t *image, uint32_t map, int16_t col, int16_t row)
{
    return (int16_t)be16(image + (map + (uint32_t)((int32_t)col * COST_COLUMN_BYTES + (int32_t)row * 2)));
}

/* path_search from hex `start` over the move graph of movement class `class`, into the two maps */
static void search_class(uint8_t *image, uint32_t cost_map, uint32_t from_map, int16_t start, int16_t class)
{
    uint32_t slot = (uint32_t)((int32_t)class * 4);
    path_search(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, from_map), start, LEGACY_WORD(image, be32(image + AI_GRAPH_LIST_ENDS + slot)),
                LEGACY_WORD(image, be32(image + AI_GRAPH_NEIGHBOURS + slot)));
}

/* $210A4: for each of the player's free units (not a turret or an astronef, neither carried nor stuck), the
 * cheapest of the -1-terminated hexes (each next to the astronef of the parallel word list) from its hex -- a
 * barge's from either of its two. Mode 0 keeps, across all units, the best (highest -cost, carriers +2 per ore
 * aboard) reachable with the points left, in the plan, and returns 1 if any was. Mode 1 takes each unit one step
 * towards its own best (a tank not onto a mountain next to another of the player's mountain tanks; only a score
 * below CLOSE_IN_WORST, i.e. a cost of 3 or more), the view and the move graphs redone after each; it returns 0
 * as soon as the points are spent, else 1 if any unit stepped. */
int16_t ai_choose_astronef_move(uint8_t *image, uint32_t plan, uint32_t hexes, uint32_t astronefs, int16_t mode)
{
    int16_t open = 0, best = PLAN_SCORE_LOW, chose = 0;
    uint32_t cost_map = be32(image + PATH_COST_MAP_PTR), barge_map = be32(image + PATH_MAP_3_PTR);
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = image[unit + UNIT_TYPE];
        if (image[unit + UNIT_OWNER] != (uint16_t)be16(image + CURRENT_PLAYER) || type == TURRET || type == ASTRONEF
            || image[unit + UNIT_FLAGS] & (FLAG_STUCK | FLAG_CARRIED))
            continue;
        if (mode)
            open = 0, best = PLAN_SCORE_LOW;
        int16_t class = (int16_t)be16(image + MOVE_CLASS_OF_TYPE + 2u * type);
        search_class(image, cost_map, be32(image + PATH_FROM_MAP_PTR), hex_number((int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW]),
                     class);
        if (type == BARGE)
            search_class(image, barge_map, be32(image + PATH_MAP_4_PTR),
                         hex_number((int8_t)image[unit + UNIT_COL2], (int8_t)image[unit + UNIT_ROW2]), class);
        uint32_t astronef = astronefs;
        for (uint32_t hex = hexes; (int16_t)be16(image + hex) >= 0; hex += HEX_PAIR_BYTES, astronef += 2) {
            int16_t col = (int16_t)be16(image + hex), row = (int16_t)be16(image + hex + 2);
            int16_t from_col = (int8_t)image[unit + UNIT_COL], from_row = (int8_t)image[unit + UNIT_ROW];
            int16_t cost = map_word(image, cost_map, col, row);
            if (type == BARGE) {
                int16_t from_rear = map_word(image, barge_map, col, row);
                if (from_rear < cost)
                    cost = from_rear, from_col = (int8_t)image[unit + UNIT_COL2], from_row = (int8_t)image[unit + UNIT_ROW2];
            }
            if (mode ? cost >= COST_UNREACHED : cost > (int16_t)(be16(image + ACTION_POINTS) - 1))
                continue;
            int16_t score = (int16_t)-cost;
            if (!mode) {
                chose = 1;
                if (ORE_CARRIERS(type))
                    score = (int16_t)(score + (int16_t)(count_ore_aboard(image, unit) * 2));
            } else if (type == TANK && hex_has_mountain(image, col, row)) {
                uint8_t *from = image + be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)from_col * BOARD_ROWS + from_row);
                uint8_t occupant = *from;
                *from = 0;
                if (has_adjacent_mountain_tank(image, col, row, image[unit + UNIT_OWNER]))
                    score = PLAN_SCORE_LOW;
                else
                    open = 1;
                *from = occupant;
            } else {
                open = 1;
            }
            if (score <= best)
                continue;
            best = score;
            wr16(image + plan + PLAN_SCORE, (uint16_t)score);
            wr32(image + plan + PLAN_UNIT, unit);
            wr32(image + plan + PLAN_HEX, be32(image + hex));
            wr16(image + plan + PLAN_TARGET, be16(image + astronef));
            wr16(image + plan + PLAN_FROM_COL, (uint16_t)from_col);
            wr16(image + plan + PLAN_FROM_ROW, (uint16_t)from_row);
        }
        if (!mode || !open || best >= CLOSE_IN_WORST)
            continue;
        chose = 1;
        search_class(image, cost_map, be32(image + PATH_FROM_MAP_PTR),
                     hex_number((int16_t)be16(image + plan + PLAN_FROM_COL), (int16_t)be16(image + plan + PLAN_FROM_ROW)), class);
        trace_path(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, be32(image + PATH_FROM_MAP_PTR)),
                   hex_number((int16_t)be16(image + plan + PLAN_HEX), (int16_t)be16(image + plan + PLAN_HEX + 2)),
                   image + PATH_COLS, image + PATH_ROWS, 1);
        const uint16_t move[] = {(uint16_t)unit_no, 1, (uint16_t)(PATH_COLS >> 16), (uint16_t)PATH_COLS, (uint16_t)(PATH_ROWS >> 16),
                                 (uint16_t)PATH_ROWS};
        ai_run_action(AI_ACT_MOVE, move);
        computer_view_update();
        ai_build_move_graphs(image);
        if ((int16_t)be16(image + ACTION_POINTS) <= 0)
            return 0;
    }
    return chose;
}

/* $20FAC: the hexes around each astronef the current player owns (PLAYER_ASTRONEF 1..NUM_PLAYERS) become targets.
 * Mode 0: while points last and a unit is found, the best-placed unit boards (ai_exec_board_astronef), the view
 * redone each round; otherwise every unit closes in a step at a time (ai_choose_astronef_move's mode 1). Nothing when
 * the player owns none */
void ai_return_to_astronefs(uint8_t *image, int16_t mode)
{
    FRAME_ARRAY(plan, PLAN_BYTES);
    FRAME_ARRAY(astronef_of_hex, ASTRONEF_OF_HEX_BYTES);
    FRAME_ARRAY(hexes, ASTRONEF_HEXES_BYTES);
    uint32_t ring = hexes, astronef_at = astronef_of_hex;
    for (int16_t p = 1; p <= (int16_t)be16(image + NUM_PLAYERS); p++) {
        uint16_t astronef_no = be16(image + PLAYER_ASTRONEF + 2u * (uint32_t)p);
        uint32_t astronef = unit_record(image, (int16_t)astronef_no);
        if (image[astronef + UNIT_OWNER] != (uint16_t)be16(image + CURRENT_PLAYER))
            continue;
        unit_neighbour_hexes(image + astronef, LEGACY_WORD(image, ring), 1);   /* each ring written over the last one's terminator */
        for (; (int16_t)be16(image + ring) >= 0; ring += HEX_PAIR_BYTES, astronef_at += 2)
            wr16(image + astronef_at, astronef_no);
    }
    if ((int16_t)be16(image + hexes) == (int16_t)HEX_LIST_END)
        return;
    int16_t found = 1;
    if (!mode) {
        while ((int16_t)be16(image + ACTION_POINTS) > 0 && found) {
            ai_build_move_graphs(image);
            found = ai_choose_astronef_move(image, plan, hexes, astronef_of_hex, 0);
            if (found)
                ai_exec_board_astronef(image, plan);
            computer_view_update();
        }
        return;
    }
    ai_build_move_graphs(image);
    while ((int16_t)be16(image + ACTION_POINTS) > 0 && found) {
        found = ai_choose_astronef_move(image, plan, hexes, astronef_of_hex, 1);
        computer_view_update();
        ai_build_move_graphs(image);
    }
}

/* ---- a weather layer's errand: ore fetched, then a unit built from it ---- */

#define AI_COMMAND_LISTS    PLAYER_BUFFER_100    /* long per player: its AI command list (each AI_COMMANDS_BYTES) */
#define ORE_RUN_LOADED      4                    /* an AI_ORE_RUN entry's byte: 1 once the ore is aboard */
#define NO_ROUTE            (-1)                 /* ai_layer_fetch_and_build's verdict when the ore is out of reach */

/* $207B6: the current player's weather layer errand (its list's AI_ORE_RUN entry {layer, ore col, ore row, loaded},
 * else a new one from ai_plan_ore_run, else AI_LIST_CHANGED). Dropped at once when the layer is no longer the
 * player's, is stuck, or -- the ore not yet aboard -- the ore is gone or now lies in another player's zone or behind
 * ORE_BLOCKING_FLAGS. Then, while points last: not loaded, the layer moves towards the hex next to the ore its route
 * reaches cheapest (AI_ACT_MOVE) and, once beside it, loads it (AI_ACT_LOAD, the entry marked loaded); loaded, it
 * builds a unit of `build_type` (CRAB or TANK, when the reserve has one: AI_ACT_BUILD on the ore's hex) and the entry
 * is dropped -- else ai_command_done drops the list's first entry and the loop goes round again (with no points
 * spent: the original runs on through the list's entries). An errand out of reach flags AI_LIST_CHANGED. */
void ai_layer_fetch_and_build(uint8_t *image, int16_t build_type)
{
    uint32_t list = be32(image + AI_COMMAND_LISTS + 4u * (uint32_t)(int16_t)be16(image + CURRENT_PLAYER));
    uint32_t entry = LEGACY_ADDRESS(find_ai_command(image + list, AI_ORE_RUN));
    if (!entry) {
        entry = LEGACY_ADDRESS(ai_plan_ore_run(image + list));
        if (!entry)
            wr16(image + AI_LIST_CHANGED, 1);
    }
    uint32_t errand = entry;
    if (!entry)
        return;
    int16_t layer_no = image[entry + 1], ore_col = image[entry + 2], ore_row = image[entry + 3];
    int16_t loaded = image[entry + ORE_RUN_LOADED];
    uint32_t layer = unit_record(image, layer_no);
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
    uint16_t ore_flags = be16(image + (be32(image + HEX_FLAGS_PTR) + (uint32_t)((int32_t)ore_col * COST_COLUMN_BYTES + (int32_t)ore_row * 2)));
    if (image[layer + UNIT_OWNER] != (uint16_t)player
        || (!loaded && image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)ore_col * BOARD_ROWS + ore_row)] < ORE_FIRST)
        || (!loaded && (ore_flags & (be16(image + OTHER_PLAYERS_BITS + 2u * (uint32_t)player) | be16(image + ORE_BLOCKING_FLAGS))))
        || image[layer + UNIT_FLAGS] & FLAG_STUCK) {
        drop_first_ai_command(image + errand);   /* the errand's own entry: over */
        return;
    }
    int16_t mask = type_block_mask(image, image[layer + UNIT_TYPE]);
    do {
        if (loaded) {
            if ((build_type == CRAB && be16(image + RESERVE_HAS_CRAB)) || (build_type == TANK && be16(image + RESERVE_HAS_TANK))) {
                const uint16_t build[] = {(uint16_t)layer_no, (uint16_t)ore_col, (uint16_t)ore_row, (uint16_t)build_type};
                ai_run_action(AI_ACT_BUILD, build);
                drop_first_ai_command(image + errand);
                errand = 0;
            } else {
                ai_command_done(image + errand);
            }
            continue;
        }
        uint32_t graph = be32(image + SCREEN_BACK_PTR);
        build_move_graph(mask, LEGACY_WORD(image, graph), LEGACY_WORD(image, graph + ROUTE_NEIGHBOURS));
        uint32_t cost_map = be32(image + PATH_COST_MAP_PTR), from_map = be32(image + PATH_FROM_MAP_PTR);
        path_search(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, from_map), hex_number((int8_t)image[layer + UNIT_COL], (int8_t)image[layer + UNIT_ROW]),
                    LEGACY_WORD(image, graph), LEGACY_WORD(image, graph + ROUTE_NEIGHBOURS));
        FRAME_ARRAY(beside, NEIGHBOUR_LIST_BYTES);
        FRAME_ARRAY(best_hex, HEX_PAIR_BYTES);
        neighbour_list(ore_col, ore_row, LEGACY_WORD(image, beside));
        int16_t cost = min_cost_hex(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, beside), LEGACY_WORD(image, best_hex));
        if (!cost) {                             /* beside the ore: load it */
            const uint16_t load[] = {(uint16_t)layer_no, (uint16_t)ore_col, (uint16_t)ore_row};
            if (ai_run_action(AI_ACT_LOAD, load)) {
                image[errand + ORE_RUN_LOADED] = 1;
                loaded = 1;
            } else {
                errand = 0;
            }
            continue;
        }
        int16_t moved = NO_ROUTE;
        if (cost < COST_UNREACHED) {
            trace_path(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, from_map),
                       hex_number((int16_t)be16(image + best_hex), (int16_t)be16(image + best_hex + 2)),
                       image + PATH_COLS, image + PATH_ROWS, (int16_t)be16(image + ACTION_POINTS));
            const uint16_t move[] = {(uint16_t)layer_no, be16(image + PATH_STEPS), (uint16_t)(PATH_COLS >> 16), (uint16_t)PATH_COLS,
                                     (uint16_t)(PATH_ROWS >> 16), (uint16_t)PATH_ROWS};
            moved = ai_run_action(AI_ACT_MOVE, move);
        }
        if (!moved) {
            errand = 0;
        } else if (moved == NO_ROUTE) {
            errand = 0;
            wr16(image + AI_LIST_CHANGED, 1);
        }
    } while ((int16_t)be16(image + ACTION_POINTS) > 0 && errand);
}

/* ---- the carriers' ore hauls: a crab or barge to the ore, loaded, then home to its astronef ---- */

/* an AI_ORE_HAUL entry's bytes, after the opcode */
#define HAUL_CARRIER        1
#define HAUL_ASTRONEF       2
#define HAUL_ORE_COL        3                    /* the ore's hex (0xff, 0xff for a carrier already full) */
#define HAUL_ORE_ROW        4
#define HAUL_HOME_COL       5                    /* the astronef's hex when planned (unused by ai_ore_haul_step) */
#define HAUL_HOME_ROW       6
#define HAUL_LOADED         7                    /* 1 once the ore is aboard: the carrier heads home */
#define HAUL_NO_COST        30000                /* the best cost before any carrier is tried */
#define HAUL_NOT_WORTH      (COST_UNREACHED + 1) /* a carried barge's ore this close to where it would be put down: skipped */
#define HAUL_NEAR_COST      3
#define BARGE_MIN_STEPS     3                    /* a barge's planned path is traced at least this far, points or not */
#define ACTION_FAILED       (-1)                 /* ai_run_action's verdict when the move could not be made */

/* the move graph of a carrier's type built on the back screen, and searched from its hex (a barge's second hex
 * too, into PATH_MAP_3 / PATH_MAP_4) */
static void search_from_carrier(uint8_t *image, uint32_t carrier, int16_t mask, uint32_t list_end, uint32_t slots)
{
    build_move_graph(mask, LEGACY_WORD(image, list_end), LEGACY_WORD(image, slots));
    path_search(path_cost_map, path_from_map, hex_number((int8_t)image[carrier + UNIT_COL], (int8_t)image[carrier + UNIT_ROW]), LEGACY_WORD(image, list_end),
                LEGACY_WORD(image, slots));
    if (image[carrier + UNIT_TYPE] == BARGE)
        path_search(path_map_3, path_map_4, hex_number((int8_t)image[carrier + UNIT_COL2], (int8_t)image[carrier + UNIT_ROW2]), LEGACY_WORD(image, list_end),
                    LEGACY_WORD(image, slots));
}

/* the cheapest reached hex of `hexes` (into best_hex) on the carrier's cost map, or on its second map for a barge
 * when that is strictly cheaper; *cost_map / *from_map = the maps it was found on. Returns its cost. */
static int16_t carrier_min_cost(uint8_t *image, uint32_t carrier, uint32_t hexes, uint32_t best_hex, uint32_t best_hex2,
                                uint32_t *cost_map, uint32_t *from_map)
{
    int16_t cost = min_cost_hex(path_cost_map, LEGACY_WORD(image, hexes), LEGACY_WORD(image, best_hex));
    *cost_map = be32(image + PATH_COST_MAP_PTR);
    *from_map = be32(image + PATH_FROM_MAP_PTR);
    if (image[carrier + UNIT_TYPE] == BARGE) {
        int16_t cost2 = min_cost_hex(path_map_3, LEGACY_WORD(image, hexes), LEGACY_WORD(image, best_hex2));
        if (cost2 < cost) {
            *cost_map = be32(image + PATH_MAP_3_PTR);
            *from_map = be32(image + PATH_MAP_4_PTR);
            cost = cost2;
            wr32(image + best_hex, be32(image + best_hex2));         /* the original's move.l of the (col, row) pair */
        }
    }
    return cost;
}

static int16_t word_at(const uint8_t *image, uint32_t at)
{
    return (int16_t)be16(image + at);
}

/* $23CB0: a new ore haul for the current player (it must own an astronef): among its carriers (ai_find_carriers),
 * for each astronef it owns, either a full carrier on the board heading home (the nearest by hex distance) or a
 * carrier -- an astronef passenger or a carried one tried from the hex it would be put down on -- going to a hex
 * beside some reachable ore, by path cost + the ore's distance from the astronef (the first of equals kept; a
 * carried barge's ore within HAUL_NEAR_COST is skipped -- a carried crab's is not). The winner's path is traced each time one improves. A winner
 * still aboard is first put down on its path's next hex (AI_ACT_UNLOAD, AI_ACT_PLACE_BARGE for a barge). Appends
 * {carrier, astronef, ore col, ore row, home col, home row, loaded} -- the home hex being the LAST owned astronef's,
 * as the original keeps it -- and returns the entry; 0 when there is no astronef, carrier or haul. */
uint32_t ai_plan_ore_haul(uint8_t *image, uint32_t list)
{
    FRAME_ARRAY(ore_hexes, ORE_HEXES_MAX * HEX_PAIR_BYTES);
    FRAME_ARRAY(beside, NEIGHBOUR_LIST_BYTES);
    FRAME_ARRAY(best_hex, HEX_PAIR_BYTES);
    FRAME_ARRAY(best_hex2, HEX_PAIR_BYTES);
    FRAME_ARRAY(entries_ref, 2);
    int16_t ore_count = list_ore_hexes(LEGACY_WORD(image, ore_hexes)), player = word_at(image, CURRENT_PLAYER);
    int16_t players = word_at(image, NUM_PLAYERS), astronef_no = 0;   /* first a flag (owns one), later the winner's astronef */
    for (int16_t n = 1; n <= players && !astronef_no; n++)
        if (image[unit_record(image, word_at(image, PLAYER_ASTRONEF + 2u * (uint32_t)n))] == (uint16_t)player)
            astronef_no = 1;
    if (!astronef_no)
        return 0;
    int16_t loaded = 0;
    if (!ai_find_carriers(player, LEGACY_WORD(image, entries_ref)))
        return 0;
    int16_t entries = word_at(image, entries_ref), best_cost = HAUL_NO_COST, best = -1;
    int16_t home_col = 0, home_row = 0, ore_col = 0, ore_row = 0;
    for (int16_t n = 1; n <= players; n++) {
        int16_t candidate_astronef = word_at(image, PLAYER_ASTRONEF + 2u * (uint32_t)n);
        uint32_t astronef = unit_record(image, candidate_astronef);
        if (image[astronef + UNIT_OWNER] != (uint16_t)player)
            continue;
        home_col = (int8_t)image[astronef + UNIT_COL];
        home_row = (int8_t)image[astronef + UNIT_ROW];
        for (int16_t i = 0; i < entries; i++) {               /* full carriers on the board: straight home */
            uint32_t carrier = be32(image + SHOOTER_UNITS + 4u * (uint32_t)i);
            if (word_at(image, CANDIDATE_COLS + 2u * (uint32_t)i) >= 0 || !transporter_full(image + carrier))
                continue;
            int16_t distance = hex_distance(home_col, home_row, (int8_t)image[carrier + UNIT_COL], (int8_t)image[carrier + UNIT_ROW]);
            if (distance < best_cost) {
                best_cost = distance;
                ore_col = ore_row = -1;
                best = i;
                loaded = 1;
                astronef_no = candidate_astronef;
            }
        }
        for (int16_t i = 0; i < entries; i++) {               /* every carrier to the ore */
            uint32_t carrier = be32(image + SHOOTER_UNITS + 4u * (uint32_t)i);
            int put_down = word_at(image, CANDIDATE_COLS + 2u * (uint32_t)i) >= 0;
            if (put_down)
                move_unit_temp(image + carrier, i);
            search_from_carrier(image, carrier, type_block_mask(image, image[carrier + UNIT_TYPE]), be32(image + AI_GRAPH_LIST_ENDS),
                                be32(image + AI_GRAPH_NEIGHBOURS));
            uint32_t ore = ore_hexes;
            for (int16_t k = 0; k < ore_count; k++, ore += HEX_PAIR_BYTES) {
                neighbour_list(word_at(image, ore), word_at(image, ore + 2), LEGACY_WORD(image, beside));
                uint32_t cost_map, from_map;
                int16_t cost = carrier_min_cost(image, carrier, beside, best_hex, best_hex2, &cost_map, &from_map);
                if (put_down && image[carrier + UNIT_TYPE] == BARGE && cost < HAUL_NEAR_COST)
                    cost = HAUL_NOT_WORTH;
                if (cost >= COST_UNREACHED)
                    continue;
                int16_t distance = hex_distance(home_col, home_row, word_at(image, ore), word_at(image, ore + 2));
                if ((int16_t)(distance + cost) >= best_cost)
                    continue;
                best_cost = (int16_t)(distance + cost);
                ore_col = word_at(image, ore);
                ore_row = word_at(image, ore + 2);
                best = i;
                loaded = 0;
                astronef_no = candidate_astronef;
                int16_t steps = word_at(image, ACTION_POINTS);
                if (image[carrier + UNIT_TYPE] == BARGE && steps < BARGE_MIN_STEPS)
                    steps = BARGE_MIN_STEPS;
                trace_path(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, from_map),
                           hex_number(word_at(image, best_hex), word_at(image, best_hex + 2)),
                           image + PATH_COLS, image + PATH_ROWS, steps);
            }
            if (put_down)
                restore_unit_pos(image + carrier);
        }
    }
    if (best < 0)
        return 0;
    uint32_t carrier = be32(image + SHOOTER_UNITS + 4u * (uint32_t)best);
    int16_t carrier_no = unit_number(image, carrier);
    if (!loaded && word_at(image, CANDIDATE_COLS + 2u * (uint32_t)best) >= 0) {   /* put down on the path's next hex first */
        uint16_t transporter = be16(image + carrier + UNIT_TRANSPORTER);
        if (image[carrier + UNIT_TYPE] == BARGE) {
            const uint16_t place[] = {transporter, (uint16_t)carrier_no, image[PATH_COLS + 1], image[PATH_ROWS + 1], image[PATH_COLS + 2],
                                      image[PATH_ROWS + 2]};
            ai_run_action(AI_ACT_PLACE_BARGE, place);
        } else {
            const uint16_t unload[] = {transporter, (uint16_t)carrier_no, image[PATH_COLS + 1], image[PATH_ROWS + 1]};
            ai_run_action(AI_ACT_UNLOAD, unload);
        }
    }
    const uint16_t haul[] = {(uint16_t)carrier_no, (uint16_t)astronef_no, (uint16_t)ore_col, (uint16_t)ore_row, (uint16_t)home_col,
                             (uint16_t)home_row, (uint16_t)loaded};
    return LEGACY_ADDRESS(append_ai_command(image + list, AI_ORE_HAUL, haul));
}

/* the haul entry no longer holds: its carrier or astronef not the player's; the ore (not yet aboard) gone, in another
 * player's zone or behind ORE_BLOCKING_FLAGS; or the carrier stuck while carried by another unit than the astronef */
static int haul_broken(const uint8_t *image, uint32_t haul, int16_t player)
{
    uint32_t carrier = unit_record(image, image[haul + HAUL_CARRIER]);
    int16_t astronef_no = image[haul + HAUL_ASTRONEF], ore_col = image[haul + HAUL_ORE_COL], ore_row = image[haul + HAUL_ORE_ROW];
    if (image[carrier + UNIT_OWNER] != (uint16_t)player || image[unit_record(image, astronef_no) + UNIT_OWNER] != (uint16_t)player)
        return 1;
    if (!image[haul + HAUL_LOADED]) {
        if (image[be32(image + UNIT_MAP_PTR) + (uint32_t)(int32_t)hex_number(ore_col, ore_row)] < ORE_FIRST)
            return 1;
        uint16_t flags = be16(image + be32(image + HEX_FLAGS_PTR) + (uint32_t)((int32_t)ore_col * COST_COLUMN_BYTES + ore_row * 2));
        if (flags & (be16(image + OTHER_PLAYERS_BITS + 2u * (uint32_t)player) | be16(image + ORE_BLOCKING_FLAGS)))
            return 1;
    }
    return (image[carrier + UNIT_FLAGS] & FLAG_STUCK) && word_at(image, carrier + UNIT_TRANSPORTER) != astronef_no;
}

/* $2416E: the current player's ore haul carried on (its list's AI_ORE_HAUL entry, else a new one from
 * ai_plan_ore_haul, else AI_HAUL_STOP) while points last: dropped when it no longer holds (haul_broken). Not loaded,
 * the carrier moves towards the hex beside the ore its route reaches cheapest and, once there, loads it (the entry
 * marked loaded; a refusal drops it). Loaded and full, it heads for a hex by its astronef's intact turrets and, once
 * there, the astronef takes the load (AI_ACT_LOAD; the entry dropped when it does); out of reach, ai_best_target picks
 * a hex towards it and the move ends the haul (AI_HAUL_STOP). Loaded but no longer full: dropped, the view updated, and
 * a new haul planned. A move that fails ends the step; one out of reach also sets AI_HAUL_STOP. */
void ai_ore_haul_step(uint8_t *image)
{
    FRAME_ARRAY(hexes, NEIGHBOUR_LIST_BYTES);
    FRAME_ARRAY(best_hex, HEX_PAIR_BYTES);
    FRAME_ARRAY(best_hex2, HEX_PAIR_BYTES);
    int16_t player = word_at(image, CURRENT_PLAYER);
    uint32_t haul = LEGACY_ADDRESS(find_ai_command(image + be32(image + AI_COMMAND_LISTS + 4u * (uint32_t)player), AI_ORE_HAUL));
    for (;;) {
        if (!haul) {
            haul = ai_plan_ore_haul(image, be32(image + AI_COMMAND_LISTS + 4u * (uint32_t)word_at(image, CURRENT_PLAYER)));
            if (!haul) {
                wr16(image + AI_HAUL_STOP, 1);
                return;
            }
        }
        player = word_at(image, CURRENT_PLAYER);
        int16_t carrier_no = image[haul + HAUL_CARRIER], astronef_no = image[haul + HAUL_ASTRONEF];
        int16_t ore_col = image[haul + HAUL_ORE_COL], ore_row = image[haul + HAUL_ORE_ROW];
        int16_t loaded = image[haul + HAUL_LOADED];
        uint32_t carrier = unit_record(image, carrier_no);
        if (haul_broken(image, haul, player)) {
            drop_first_ai_command(image + haul);
            return;
        }
        int16_t mask = type_block_mask(image, image[carrier + UNIT_TYPE]);
        int replan = 0;
        do {
            uint32_t graph = be32(image + SCREEN_BACK_PTR);
            search_from_carrier(image, carrier, mask, graph, graph + ROUTE_NEIGHBOURS);
            if (loaded) {
                if (!transporter_full(image + carrier)) {
                    replan = 1;
                    break;
                }
                unit_neighbour_hexes(image + unit_record(image, astronef_no), LEGACY_WORD(image, hexes), 1);
            } else {
                neighbour_list(ore_col, ore_row, LEGACY_WORD(image, hexes));
            }
            if (be16(image + hexes) == HEX_LIST_END) {
                drop_first_ai_command(image + haul);
                return;
            }
            uint32_t cost_map, from_map;
            int16_t cost = carrier_min_cost(image, carrier, hexes, best_hex, best_hex2, &cost_map, &from_map);
            if (!cost) {
                if (loaded) {                                 /* home: the astronef takes the load */
                    const uint16_t load[] = {(uint16_t)astronef_no, be16(image + best_hex), be16(image + best_hex + 2)};
                    if (ai_run_action(AI_ACT_LOAD, load))
                        drop_first_ai_command(image + haul);
                    return;
                }
                const uint16_t load[] = {(uint16_t)carrier_no, (uint16_t)ore_col, (uint16_t)ore_row};
                if (!ai_run_action(AI_ACT_LOAD, load)) {
                    drop_first_ai_command(image + haul);
                    return;
                }
                image[haul + HAUL_LOADED] = 1;
                loaded = 1;
                continue;
            }
            uint32_t target = best_hex;
            int16_t moved = ACTION_FAILED;
            if (cost >= COST_UNREACHED) {
                if (!loaded)
                    target = 0;
                else if (ai_best_target(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, hexes), LEGACY_WORD(image, best_hex), LEGACY_WORD(image, best_hex2))
                         >= hex_distance(word_at(image, best_hex), word_at(image, best_hex + 2), word_at(image, best_hex2),
                                         word_at(image, best_hex2 + 2)))
                    target = 0;
                else
                    target = best_hex2;                       /* the move's verdict is ignored: the haul ends */
            }
            if (target) {
                trace_path(LEGACY_WORD(image, cost_map), LEGACY_WORD(image, from_map),
                           hex_number(word_at(image, target), word_at(image, target + 2)),
                           image + PATH_COLS, image + PATH_ROWS, word_at(image, ACTION_POINTS));
                const uint16_t move[] = {(uint16_t)carrier_no, be16(image + PATH_STEPS), (uint16_t)(PATH_COLS >> 16), (uint16_t)PATH_COLS,
                                         (uint16_t)(PATH_ROWS >> 16), (uint16_t)PATH_ROWS};
                int16_t verdict = ai_run_action(AI_ACT_MOVE, move);
                if (target == best_hex)
                    moved = verdict;
            }
            if (!moved)
                return;
            if (moved == ACTION_FAILED) {
                wr16(image + AI_HAUL_STOP, 1);
                return;
            }
        } while (word_at(image, ACTION_POINTS) > 0);
        if (!replan)
            return;                                           /* the points ran out */
        drop_first_ai_command(image + haul);                   /* loaded but no longer full: a new haul */
        computer_view_update();
        haul = 0;
    }
}
