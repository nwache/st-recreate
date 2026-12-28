/* The computer's tactics, native whole: the counting and value helpers, the shot range, the hexes within 3, the
 * sinking, the mountain-tank rule, the move graphs and the sinker's turn (batch 160); the shooter candidates, the
 * planners and their executors, the single steps, the gathering at the astronefs, the layer's errand and the ore hauls
 * (batch 161: plans as struct ai_plan, the candidate lists and best scores pinned here). Verified on target by
 * atari/splice/test_splice.py (gen_units.py, gen_batch3/4/6/8/28/94 and the AI batches). */
#include "machine.h"
#include "units.h"
#include "cargo.h"
#include "players.h"
#include "hex.h"
#include "pathfind.h"
#include "misc.h"
#include "tos.h"
#include "screen.h"
#include "ai_script.h"
#include "crt0.h"
#include "text.h"
#include "gfx.h"
#include "addrs.h"
#include "fmp_at.h"

/* $20EAA */
uint32_t unit_carries_ore(const uint8_t *unit)
{
    for (int slot = 0; slot < CARGO_SLOTS; slot++)
        if (unit[UNIT_CARGO + slot] >= ORE_FIRST)
            return 1;
    return 0;
}

/* $20F72 */
int16_t count_ore_aboard(const uint8_t *unit)
{
    int16_t ore = 0;
    for (int slot = 0; slot < CARGO_SLOTS; slot++)
        if (unit[UNIT_CARGO + slot] >= ORE_FIRST)
            ore++;
    return ore;
}

/* $23B5A: the first unit (1..84) of that owner and type, 0 if none */
int16_t find_unit_of_type(int16_t player, int16_t type)
{
    const uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT)
        if (unit[UNIT_OWNER] == (uint16_t)player && unit[UNIT_TYPE] == (uint16_t)type)
            return n;
    return 0;
}

/* $22808 */
void spend_action_point(void)
{
    action_points = (int16_t)(action_points - 1);
    action_points_spent = (int16_t)(action_points_spent + 1);
}

/* $20E06: the counters are cleared, then each of the player's units counts by type (types 0, 4, 8 and
 * anything from 10 up are not counted) */
void ai_count_units_by_type(int16_t player)
{
    static int16_t *const counter[] = {0, &ai_tanks, &ai_super_tanks, &ai_boats, 0, &ai_crabs, &ai_barges, &ai_layers, 0,
                                       &ai_astronefs};
    static int16_t *const cleared[] = {&ai_boats, &ai_layers, &ai_crabs, &ai_tanks, &ai_astronefs, &ai_barges, &ai_super_tanks};
    for (unsigned i = 0; i < sizeof cleared / sizeof cleared[0]; i++)
        *cleared[i] = 0;
    const uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = unit[UNIT_TYPE];
        if (unit[UNIT_OWNER] != (uint16_t)player || type >= sizeof counter / sizeof counter[0] || !counter[type])
            continue;
        *counter[type] = (int16_t)(*counter[type] + 1);
    }
}

/* the take-off cost of player `player`'s astronef when the current player holds it, 4 - its turrets left
 * (TURRETS_PER_ASTRONEF + 1 - count_turrets_left); else 0 */
static int16_t astronef_take_off_cost(int16_t player)
{
    const uint8_t *record = unit_record_at(player_astronef[player]);
    if (record[UNIT_OWNER] != (uint16_t)current_player)
        return 0;
    return (int16_t)(TURRETS_PER_ASTRONEF + 1 - count_turrets_left(record[UNIT_SLOT]));
}

/* $20F1A: astronef_take_off_cost summed over players 1 .. num_players - 1 (one short of ai_take_off_cost's
 * loop); unreferenced in the original */
int16_t sum_take_off_cost(void)
{
    int16_t sum = 0;
    for (int16_t player = 1; player < num_players; player++)
        sum = (int16_t)(sum + astronef_take_off_cost(player));
    return sum;
}

/* $215D4: turn 25 -- the take-off cost of the astronefs the current player holds, 4 - turrets left each */
void ai_take_off_cost(void)
{
    action_points_spent = 0;
    int16_t players = num_players;
    for (int16_t player = 1; player <= players; player++) {
        int16_t cost = astronef_take_off_cost(player);
        action_points_spent = (int16_t)(action_points_spent + cost);
    }
}

/* $22228: hex_in_fire_range with the shooter at (col, row): range 2, 3 for a super tank or a tank on a
 * mountain (hex flag 4); the target's own hex is not in range */
uint32_t in_shot_range(const uint8_t *shooter, int16_t col, int16_t row, int16_t target_col, int16_t target_row)
{
    int16_t range = unit_fire_range(shooter, col, row);
    int16_t distance = hex_distance(target_col, target_row, col, row);
    return distance != 0 && distance <= range;
}

/* $20EE4: the four cargo bytes add up to 0 */
uint32_t unit_empty(const uint8_t *unit)
{
    uint16_t sum = 0;
    for (int slot = 0; slot < CARGO_SLOTS; slot++)
        sum = (uint16_t)(sum + unit[UNIT_CARGO + slot]);
    return sum == 0;
}

/* $2219E: the on-board hexes of the 37-entry ring table around (col, row), the centre left out; the list
 * ends with a -1 column word */
void hexes_within_3(int16_t col, int16_t row, int16_t *out)
{
    const int8_t *rows = (col & 1) ? ring_row_deltas_odd : ring_row_deltas_even;
    for (int16_t i = 0; i < RING_ENTRIES; i++) {
        int16_t hex_col = (int16_t)(col + ring_col_deltas[i]), hex_row = (int16_t)(row + rows[i]);
        if ((hex_col == col && hex_row == row) || !(uint16_t)hex_on_board(hex_col, hex_row))
            continue;
        *out++ = hex_col;
        *out++ = hex_row;
    }
    *out = HEX_LIST_END;
}

/* $22762: the unit's worth as a target -- its type's value; a crab, barge or layer adds its cargo (5 per
 * ore item, the type value of a carried unit); a turret that is its astronef's last is worth 3000 */
int16_t ai_unit_value(const uint8_t *unit)
{
    const int16_t *values = ai_unit_values;
    uint8_t type = unit[UNIT_TYPE];
    int16_t value = values[type];
    if (type == LAYER || type == BARGE || type == CRAB) {
        for (int slot = 0; slot < CARGO_SLOTS; slot++) {
            int16_t item = unit[UNIT_CARGO + slot];
            if (!item)
                continue;
            if (item >= ORE_FIRST)
                value = (int16_t)(value + ORE_VALUE);
            else
                value = (int16_t)(value + values[unit_record_at(item)[UNIT_TYPE]]);
        }
    } else if (type == TURRET && count_turrets_left(unit[UNIT_SLOT]) == 1) {
        value = LAST_TURRET_VALUE;
    }
    return value;
}

/* $23B9A: unless it is carried, the unit's hex is cleared and it is destroyed */
void sink_unit(int16_t unit_no)
{
    const uint8_t *unit = unit_record_at(unit_no);
    if (unit[UNIT_FLAGS] & FLAG_CARRIED)
        return;
    unit_map[board_index((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW])] = 0;
    destroy_unit(unit_no);
}

/* ---- the shooter candidates ---- */

FMP_AT(0x2b27c) uint8_t *shooter_units[CANDIDATES];
FMP_AT(0x2baec) int16_t shooter_total;
FMP_AT(0x2baee) int16_t shooter_count;
FMP_AT(0x2bab0) int16_t capture_best_score;
FMP_AT(0x2bab2) int16_t shot_best_score;
/* the original's words: tank-like 0, super-tank-like 1, boat-like 2 (types 2, 3 and 6); the rest 0 */
FMP_AT(0x29e4a) const int16_t move_class_of_type[UNIT_TYPE_COUNT] = {0, 0, 1, 2, 0, 0, 2, 0, 0, 0, 0};

/* one entry of the candidate lists: the unit and, with_hex, the hex it acts from (else only the column, OWN_HEX) */
static void add_candidate(int16_t index, uint8_t *unit, int16_t col, int16_t row, int with_hex)
{
    shooter_units[index] = unit;
    shooter_cols[index] = with_hex ? col : (int16_t)OWN_HEX;
    if (with_hex)
        shooter_rows[index] = row;
}

/* the candidate a unit that is not aboard an astronef makes: a free unit from its own hex, a carried one from
 * its transporter's -- or none when that unit is stuck. Returns CANDIDATE_ABOARD for an astronef passenger
 * (the caller decides), else whether it added one. */
int candidate_unless_aboard(uint8_t *unit, int16_t *entries)
{
    const uint8_t *mover = unit;
    if (unit[UNIT_FLAGS] & FLAG_CARRIED) {
        int16_t transporter = (int16_t)be16(unit + UNIT_TRANSPORTER);
        if (transporter >= ASTRONEF_FIRST && transporter < ASTRONEF_END)
            return CANDIDATE_ABOARD;
        mover = unit_record_at(transporter);
    }
    if (mover[UNIT_FLAGS] & FLAG_STUCK)
        return 0;
    if (mover == unit)
        add_candidate((*entries)++, unit, 0, 0, 0);
    else
        add_candidate((*entries)++, unit, (int8_t)mover[UNIT_COL], (int8_t)mover[UNIT_ROW], 1);
    return 1;
}

/* an astronef passenger's candidates: one per intact turret of its slot, from the turret's hex. Returns
 * whether there was one. */
int turret_candidates(uint8_t *unit, int16_t *entries)
{
    uint8_t slot = unit[UNIT_SLOT];
    int any = 0;
    for (int16_t i = 0; i < TURRETS_PER_ASTRONEF; i++) {
        const uint8_t *turret = unit_record_at(player_turrets[slot][i]);
        if (turret[UNIT_FLAGS] & FLAG_DESTROYED)
            continue;
        any = 1;
        add_candidate((*entries)++, unit, (int8_t)turret[UNIT_COL], (int8_t)turret[UNIT_ROW], 1);
    }
    return any;
}

/* $2229C: the player's units that can shoot this turn, into the candidate lists: tanks, super tanks and boats
 * that are not stuck; a carried one from its transporter's hex (unless the transporter is stuck); one aboard an
 * astronef once per intact turret of its own slot, at most two per type and slot; turrets too when asked.
 * *out_count = the entries; returns the shooters (an astronef passenger counts once, intact turret or not). */
int16_t ai_find_shooters(int16_t player, int16_t *out_count, int16_t with_turrets)
{
    int16_t aboard[SHOOTER_GROUP_BYTES / SHOOTER_GROUP_ROW][SHOOTER_GROUP_ROW / 2] = {0};   /* the original's 50-byte local */
    uint8_t *unit = unit_first;
    int16_t entries = 0, shooters = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = unit[UNIT_TYPE];
        if (type == TURRET) {
            if (with_turrets && unit[UNIT_OWNER] == (uint16_t)player && !(unit[UNIT_FLAGS] & FLAG_DESTROYED)) {
                add_candidate(entries++, unit, 0, 0, 0);
                shooters++;
            }
            continue;
        }
        if (type < TANK || type > BOAT || unit[UNIT_OWNER] != (uint16_t)player)
            continue;
        int added = candidate_unless_aboard(unit, &entries);
        if (added != CANDIDATE_ABOARD) {
            shooters += (int16_t)added;
            continue;
        }
        int16_t *group = &aboard[type][unit[UNIT_SLOT]];
        if (*group >= SHOOTERS_PER_TURRET_GROUP)
            continue;
        if (turret_candidates(unit, &entries))
            *group = (int16_t)(*group + 1);
        shooters++;
    }
    *out_count = entries;
    return shooters;
}

/* the hex has HEX_MOUNTAIN (the original's btst on its flags word's low byte) */
static uint32_t hex_has_mountain(int16_t col, int16_t row)
{
    return hex_flags[board_index(col, row)] & HEX_MOUNTAIN;
}

/* $22A3C: the unit number of a tank of the player on a mountain next to (col, row), else 0 */
int16_t has_adjacent_mountain_tank(int16_t col, int16_t row, int16_t player)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(&next_col, &next_row, dir);
        if (!hex_has_mountain(next_col, next_row))
            continue;
        int16_t occupant = unit_map[board_index(next_col, next_row)];
        if (occupant == 0 || occupant >= ORE_FIRST)
            continue;
        const uint8_t *unit = unit_record_at(occupant);
        if (unit[UNIT_OWNER] == (uint16_t)player && unit[UNIT_TYPE] == TANK)
            return occupant;
    }
    return 0;
}

/* $22AFA: the PENALTY rule -- every tank of the player on a mountain next to another such tank; with
 * `apply` its flags byte becomes FLAG_STUCK. Returns 1 when there was one. */
int16_t check_mountain_tanks(int16_t player, int16_t apply)
{
    int16_t found = 0;
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++) {
            int16_t occupant = unit_map[board_index(col, row)];
            if (occupant == 0 || occupant >= ORE_FIRST)
                continue;
            uint8_t *unit = unit_record_at(occupant);
            if (unit[UNIT_TYPE] != TANK || unit[UNIT_OWNER] != (uint16_t)player || !hex_has_mountain(col, row)
                || !has_adjacent_mountain_tank(col, row, player))
                continue;
            if (apply)
                unit[UNIT_FLAGS] = FLAG_STUCK;
            found = 1;
        }
    return found;
}

/* $2162E: the move graph for each of the three movement classes (unit types 1..3's barred flags, the other
 * players' bits, HEX_OFF_BOARD | HEX_OCCUPIED) into the AI's graph pairs */
void ai_build_move_graphs(void)
{
    uint16_t others = (uint16_t)other_players_bits[current_player];
    for (int class = 0; class < AI_MOVE_CLASSES; class++) {
        int16_t mask = (int16_t)(unit_terrain_masks[class + 1] | others | HEX_OFF_BOARD | HEX_OCCUPIED);
        build_move_graph(mask, ai_graph_list_ends[class], (int16_t *)ai_graph_neighbours[class]);
    }
}

static const int16_t kind5_victim_types[] = {LAYER, SUPER_TANK, BARGE, BOAT, CRAB, TANK};   /* the first found sinks */

/* $23A2C: one turn in four (Random & 3 == 0): an active human player picked at random (player 0 when there is
 * none), half the time (Random bit 0 clear) its saved action points wiped, and its first unit of the first type
 * of kind5_victim_types it has sunk. With every pick from Random, the player loop repeats until one is valid. */
void ai_kind5_sink_human_unit(void)
{
    if (xbios_random() & KIND5_ONE_TURN_IN)
        return;
    int16_t humans = 0, player = 0;
    for (int16_t p = 1; p <= num_players; p++)
        if (!player_is_computer[p] && player_active[p])
            humans++;
    if (humans) {
        do
            player = (int16_t)((xbios_random() & KIND5_PLAYER_BITS) + 1);
        while (!player_active[player] || player_is_computer[player] || player > num_players);
    }
    if (!(xbios_random() & 1))
        saved_action_points[player] = 0;
    for (unsigned i = 0; i < sizeof kind5_victim_types / sizeof kind5_victim_types[0]; i++) {
        int16_t unit_no = find_unit_of_type(player, kind5_victim_types[i]);
        if (unit_no) {
            sink_unit(unit_no);
            return;
        }
    }
}

/* ---- the planners: a capture, a shot or an astronef capture by the shooter candidates ---- */

#define HEX_PAIR_WORDS      (HEX_PAIR_BYTES / 2) /* a hex list entry: col, row */

static int16_t hex_number(int16_t col, int16_t row)
{
    return (int16_t)(col * BOARD_ROWS + row);
}

/* a unit record's number (the original's ldiv_signed by the record size) */
static int16_t unit_number(const uint8_t *unit)
{
    return (int16_t)((int32_t)(unit - unit_table) / (1 << UNIT_RECORD_SHIFT));
}

/* shooter candidate n tried from its candidate hex (shooter_cols / rows, low bytes) when it has one: its own col and
 * row saved in `own` first; nonzero when moved */
static int to_candidate_hex(uint8_t *unit, int16_t n, uint8_t own[2])
{
    own[0] = unit[UNIT_COL], own[1] = unit[UNIT_ROW];
    if (shooter_cols[n] < 0)
        return 0;
    unit[UNIT_COL] = (uint8_t)shooter_cols[n];
    unit[UNIT_ROW] = (uint8_t)shooter_rows[n];
    return 1;
}

static void back_from_candidate_hex(uint8_t *unit, const uint8_t own[2])
{
    unit[UNIT_COL] = own[0], unit[UNIT_ROW] = own[1];
}

/* the planners' shortcuts: work skipped only where no plan can come of it, so the plans are the original's. Not in the
 * pinned builds, whose maps and graphs are compared with the original's; FMP_AI_EXHAUSTIVE leaves them out of a release
 * build too, which atari/release/test_ai_plans.py compares with the real one */
#if defined(FMP_PINNED) || defined(FMP_AI_EXHAUSTIVE)
#define AI_SHORTCUTS        0
#else
#define AI_SHORTCUTS        1
#endif

/* how far a planner's search goes when it rejects a move this turn cannot pay for: to the turn's points, where every
 * farther hex stays COST_UNREACHED and is rejected all the same */
#define TURN_REACH          (AI_SHORTCUTS ? action_points : COST_UNREACHED)

/* path_search_within `most` steps from hex `start` over movement class `class`'s graph of a set (ai_graph_list_ends /
 * _neighbours, or the _2 set), into the two maps */
static void search_graph(int16_t most, int16_t *cost_map, int16_t *from_map, int16_t start, int16_t *const *ends,
                         uint8_t *const *neighbours, int16_t class)
{
    path_search_within(most, cost_map, from_map, start, ends[class], (int16_t *)neighbours[class]);
}

/* ...within the turn's reach from the unit's hex over its type's class (type - 1) */
static void search_from_unit(const uint8_t *unit, int16_t *cost_map, int16_t *from_map, int16_t *const *ends, uint8_t *const *neighbours)
{
    search_graph(TURN_REACH, cost_map, from_map, hex_number((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]), ends, neighbours,
                 (int16_t)(unit[UNIT_TYPE] - 1));
}

/* the word of a hex list entry's hex in a word-per-hex map */
static int16_t *entry_word(int16_t *map, const int16_t *entry)
{
    return &map[board_index(entry[0], entry[1])];
}

/* $2374E: for each enemy astronef with no turret left, the hexes next to its turrets, and for each the
 * cheapest of the player's shooter candidates (ai_find_shooters, each tried from its candidate hex) to reach it;
 * a move within this turn's points marks a capture possible, and the cheapest goes into `plan` (of equal ones the
 * original's first, by hex and then by shooter; it searched again for every hex, here once a shooter). No shooter at
 * all returns 0 straight away, whatever an earlier astronef found. */
int16_t ai_plan_astronef_capture(struct ai_plan *plan)
{
    int16_t hexes[TURRET_HEXES_BYTES / 2];
    int16_t found = 0, best = COST_UNREACHED, player = current_player;
    for (int16_t p = 1; p <= num_players; p++) {
        const uint8_t *astronef = unit_record_at(player_astronef[p]);
        uint8_t owner = astronef[UNIT_OWNER], slot = astronef[UNIT_SLOT];
        if (!owner || owner == (uint16_t)player || count_turrets_left(slot))
            continue;
        int16_t shooters = ai_find_shooters(player, &shooter_count, 0);
        shooter_total = shooters;
        if (shooters < 1)
            return 0;
        int16_t *cost_map = path_cost_map, *end = hexes;
        ai_build_move_graphs();
        for (int k = 0; k < TURRETS_PER_ASTRONEF; k++) {
            const uint8_t *turret = unit_record_at(player_turrets[slot][k]);
            end = collect_neighbour_hexes((int8_t)turret[UNIT_COL], (int8_t)turret[UNIT_ROW], (int8_t)astronef[UNIT_COL],
                                          (int8_t)astronef[UNIT_ROW], end);
        }
        *end = (int16_t)HEX_LIST_END;
        if (hexes[0] < 0)
            continue;
        const int16_t *best_hex = hexes;         /* the best plan's entry; an earlier astronef's keeps a tie */
        for (int16_t n = 0; n < shooter_count; n++) {
            uint8_t *unit = shooter_units[n];
            uint8_t own[2];
            int elsewhere = to_candidate_hex(unit, n, own);
            search_from_unit(unit, cost_map, path_from_map, ai_graph_list_ends, ai_graph_neighbours);
            for (const int16_t *hex = hexes; hex[0] >= 0; hex += HEX_PAIR_WORDS) {
                int16_t cost = *entry_word(cost_map, hex);
                if (cost > (int16_t)(action_points - 1))
                    continue;
                found = 1;
                if (cost > best || (cost == best && hex >= best_hex))
                    continue;
                best = cost, best_hex = hex;
                plan->score = cost;
                plan->unit = unit;
                plan->col = hex[0], plan->row = hex[1];
                plan->target = player_astronef[p];
                plan->from_col = (int8_t)unit[UNIT_COL], plan->from_row = (int8_t)unit[UNIT_ROW];
            }
            if (elsewhere)
                back_from_candidate_hex(unit, own);
        }
    }
    return found;
}

/* the hex_flags bits a unit of `type` may not cross: its type's barred bits, the other players' zones, off-board
 * halves and occupied hexes */
static int16_t type_block_mask(uint8_t type)
{
    return (int16_t)(unit_terrain_masks[type] | other_players_bits[current_player] | HEX_OFF_BOARD | HEX_OCCUPIED);
}

/* the set's move graphs (as search_graph's) of the three classes updated around two hexes, class by class (the
 * first hex first); a class's blocking mask is its type's (class + 1) */
static void graphs_around_pair(int16_t *const *ends, uint8_t *const *neighbours, int16_t col_a, int16_t row_a, int16_t col_b,
                               int16_t row_b)
{
    for (int16_t class = 0; class < AI_MOVE_CLASSES; class++) {
        int16_t mask = type_block_mask((uint8_t)(class + 1));
        update_move_graph_around(col_a, row_a, mask, ends[class], (int16_t *)neighbours[class]);
        update_move_graph_around(col_b, row_b, mask, ends[class], (int16_t *)neighbours[class]);
    }
}

static int tank_on_mountain(const uint8_t *unit)
{
    return unit[UNIT_TYPE] == TANK && hex_has_mountain((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]);
}

/* a planner's first unit put on one of its hexes for real while the second is searched: what it changed */
struct trial_move {
    uint8_t *unit;
    int16_t col, row;                            /* where it stood (its candidate hex when tried from one) */
    int16_t to_col, to_row;
    uint8_t *on_map, *to_map;                    /* its unit_map bytes there and on the trial hex */
    uint16_t *flags, *to_flags;                  /* ...and hex_flags words (of the map hex_flags points at) */
    uint8_t was_on_map;
    uint16_t was_flags, was_to_flags;
};

/* the unit onto hex `to`: off its own (the unit map and HEX_OCCUPIED, unless it is carried), its number and
 * HEX_OCCUPIED on the new one, its col and row moved, the set's move graphs patched around both. Returns whether it
 * is a tank on a mountain there. */
static int trial_move_to(struct trial_move *trial, uint8_t *unit, const int16_t *to, int16_t *const *ends,
                         uint8_t *const *neighbours)
{
    trial->unit = unit;
    trial->col = (int8_t)unit[UNIT_COL], trial->row = (int8_t)unit[UNIT_ROW];
    trial->to_col = to[0], trial->to_row = to[1];
    trial->on_map = &unit_map[board_index(trial->col, trial->row)];
    trial->to_map = &unit_map[board_index(trial->to_col, trial->to_row)];
    trial->flags = &hex_flags[board_index(trial->col, trial->row)];
    trial->to_flags = &hex_flags[board_index(trial->to_col, trial->to_row)];
    trial->was_on_map = *trial->on_map;
    trial->was_flags = *trial->flags, trial->was_to_flags = *trial->to_flags;
    if (!(unit[UNIT_FLAGS] & FLAG_CARRIED)) {
        *trial->on_map = 0;
        *trial->flags &= (uint16_t)~HEX_OCCUPIED;
    }
    *trial->to_map = (uint8_t)unit_number(unit);
    *trial->to_flags |= HEX_OCCUPIED;
    unit[UNIT_COL] = (uint8_t)to[0], unit[UNIT_ROW] = (uint8_t)to[1];
    int on_mountain = unit[UNIT_TYPE] == TANK && (*trial->to_flags & HEX_MOUNTAIN);
    graphs_around_pair(ends, neighbours, trial->col, trial->row, trial->to_col, trial->to_row);
    return on_mountain;
}

/* ...and all put back, the graphs patched around both hexes again (the trial hex first) */
static void trial_move_undo(const struct trial_move *trial, int16_t *const *ends, uint8_t *const *neighbours)
{
    trial->unit[UNIT_COL] = (uint8_t)trial->col, trial->unit[UNIT_ROW] = (uint8_t)trial->row;
    *trial->to_map = 0;
    *trial->on_map = trial->was_on_map;
    *trial->to_flags = trial->was_to_flags;
    *trial->flags = trial->was_flags;
    graphs_around_pair(ends, neighbours, trial->to_col, trial->to_row, trial->col, trial->row);
}

/* a two-unit plan (a capture or a shot) recorded: the first unit's trial, the second from where it stands to hex2 */
static void record_pair_plan(struct ai_plan *plan, int16_t score, const struct trial_move *first, uint8_t *second,
                             const int16_t *hex2, const uint8_t *target, int16_t bonus)
{
    plan->score = score;
    plan->unit = first->unit, plan->unit2 = second;
    plan->col = first->to_col, plan->row = first->to_row;
    plan->col2 = hex2[0], plan->row2 = hex2[1];
    plan->target = unit_number(target);
    plan->from_col = first->col, plan->from_row = first->row;
    plan->from2_col = (int8_t)second[UNIT_COL], plan->from2_row = (int8_t)second[UNIT_ROW];
    plan->bonus = bonus;
}

/* the most one of the shooter candidates adds to a plan's score */
static int16_t best_shooter_worth(void)
{
    int16_t best = (int16_t)PLAN_SCORE_LOW;      /* the values are 0 or less: a super tank risked costs points */
    for (int16_t n = 0; n < shooter_count; n++)
        if (ai_type_values[shooter_units[n][UNIT_TYPE]] > best)
            best = ai_type_values[shooter_units[n][UNIT_TYPE]];
    return best;
}

/* a planner's shortcut: whether plans that score at most `most` are to be skipped, all below the `best` so far (an equal
 * one still replaces it) */
static int cannot_win(int16_t most, int16_t best)
{
    return AI_SHORTCUTS && most < best;
}

/* $22CDE: a capture of `target` by two shooter candidates (each tried from its candidate hex) on two of its
 * neighbour hexes: for each first unit and hex in reach (by path_cost_map's search, leaving 2 points) the unit is
 * put there for real (trial_move_to, all put back after) and each second unit searched (path_map_3) to each hex.
 * Score: twice the target's worth plus both units' (ai_type_values) less both moves; a tank on a mountain next to a
 * tank target (or the first unit on a mountain with the second's hex next to it and a mountain too) is a bonus point
 * that costs a score point. Within the turn's points and at least capture_best_score, the pair goes into `plan` and
 * the score becomes the best; as a shortcut, what cannot reach it is skipped (cannot_win). 0 for a turret, a pontoon or
 * an astronef. */
int16_t ai_plan_capture(uint8_t *target, struct ai_plan *plan)
{
    int16_t hexes[CAPTURE_HEXES_BYTES / 2];
    int16_t found = 0, worth = (int16_t)(ai_unit_value(target) << 1);
    int target_on_mountain = tank_on_mountain(target);
    uint8_t type = target[UNIT_TYPE];
    if (type == TURRET || type == PONTOON || type == ASTRONEF)
        return 0;
    unit_neighbour_hexes(target, hexes, 0);
    int16_t most_second = best_shooter_worth();
    for (int16_t n = 0; n < shooter_count; n++) {
        uint8_t *first = shooter_units[n];
        int16_t first_worth = ai_type_values[first[UNIT_TYPE]], most = (int16_t)(worth + first_worth + most_second);
        if (cannot_win(most, capture_best_score))
            continue;
        uint8_t first_own[2];
        int first_moved = to_candidate_hex(first, n, first_own);
        search_from_unit(first, path_cost_map, path_from_map, ai_graph_list_ends, ai_graph_neighbours);
        int16_t *first_costs = path_cost_map;
        for (const int16_t *hex1 = hexes; hex1[0] >= 0; hex1 += HEX_PAIR_WORDS) {
            int16_t cost1 = *entry_word(first_costs, hex1);
            if ((!cost1 && first_moved) || cost1 > (int16_t)(action_points - 2)
                || cannot_win((int16_t)(most - cost1), capture_best_score))
                continue;
            struct trial_move trial;
            int first_on_mountain = trial_move_to(&trial, first, hex1, ai_graph_list_ends, ai_graph_neighbours);
            for (int16_t m = 0; m < shooter_count; m++) {
                uint8_t *second = shooter_units[m];
                int16_t second_worth = ai_type_values[second[UNIT_TYPE]];
                if (second == first || cannot_win((int16_t)(worth + first_worth + second_worth - cost1), capture_best_score))
                    continue;
                uint8_t second_own[2];
                int second_moved = to_candidate_hex(second, m, second_own);
                search_from_unit(second, path_map_3, path_map_4, ai_graph_list_ends, ai_graph_neighbours);
                int16_t *second_costs = path_map_3;
                for (const int16_t *hex2 = hexes; hex2[0] >= 0; hex2 += HEX_PAIR_WORDS) {
                    int16_t cost2 = *entry_word(second_costs, hex2), moves = (int16_t)(cost1 + cost2);
                    if ((!cost2 && second_moved) || moves > (int16_t)(action_points - 1))
                        continue;
                    int16_t bonus = 0, score = (int16_t)(worth + first_worth + second_worth - moves);
                    if (score < capture_best_score)
                        continue;
                    if (target_on_mountain) {
                        if (first_on_mountain)
                            bonus++, score--;
                        if (tank_on_mountain(second))
                            bonus++, score--;
                    } else if (first_on_mountain && (int16_t)hexes_adjacent(hex1[0], hex1[1], hex2[0], hex2[1])
                               && hex_has_mountain(hex2[0], hex2[1])) {
                        bonus++, score--;
                    }
                    if ((int16_t)(moves + bonus) > (int16_t)(action_points - 1) || score < capture_best_score)
                        continue;
                    found = 1;
                    capture_best_score = score;
                    record_pair_plan(plan, score, &trial, second, hex2, target, bonus);
                }
                if (second_moved)
                    back_from_candidate_hex(second, second_own);
            }
            trial_move_undo(&trial, ai_graph_list_ends, ai_graph_neighbours);
        }
        if (first_moved)
            back_from_candidate_hex(first, first_own);
    }
    return found;
}

#define NOT_FROM_HERE       INT32_MIN            /* shot_cost: a turret, from any hex but its own */

/* a shooter's move cost to a list entry's hex: by `costs` (its search), but a turret fires only from where it stands
 * -- cost 0 there, NOT_FROM_HERE elsewhere */
static int32_t shot_cost(const uint8_t *unit, int16_t *costs, const int16_t *entry)
{
    if (unit[UNIT_TYPE] != TURRET)
        return *entry_word(costs, entry);
    int at = (int8_t)unit[UNIT_COL] == entry[0] && (int8_t)unit[UNIT_ROW] == entry[1];
    return at ? 0 : NOT_FROM_HERE;
}

/* hex_flags copied to hex_flags_scratch, which hex_flags then points at, and the hexes `enemy`'s loss would
 * open cleared of its owner's bit there (mark_fire_zone). A second call copies the overlay onto itself -- hex_flags already points there -- and marks it
 * again, as the original does */
static void overlay_fire_zone(const uint8_t *enemy)
{
    crt_memmove((const uint8_t *)hex_flags, (uint8_t *)hex_flags_scratch, BOARD_HEXES * HEX_FLAG_BYTES);
    hex_flags = hex_flags_scratch;
    mark_fire_zone(enemy);
}

/* the second set of move graphs (ai_graph_list_ends_2 / _neighbours_2) built on `target`'s overlay (overlay_fire_zone);
 * hex_flags left pointing at it */
static void build_overlay_graphs(const uint8_t *target)
{
    overlay_fire_zone(target);
    for (int16_t class = 0; class < AI_MOVE_CLASSES; class++)
        build_move_graph(type_block_mask((uint8_t)(class + 1)), ai_graph_list_ends_2[class], (int16_t *)ai_graph_neighbours_2[class]);
}

/* $2176C: a shot at `target` by two shooter candidates with shots left (each tried from its candidate hex), from
 * two hexes within 3 of it that in_shot_range allows. As ai_plan_capture -- the first unit put on its hex for real
 * and all put back, the second searched (path_map_3), both within this turn's points less 2 -- but for a target up
 * to a turret the hex flags are first overlaid with its fire zone (overlay_fire_zone, hex_flags put back after),
 * and the second set of move graphs built on them (build_overlay_graphs: as a shortcut, only once a first unit has a
 * hex to shoot from), which the second search and the graph patches use (the first search keeps the main set; the
 * patches go into the overlay). Score: the target's worth plus both units' less both moves, less SHOT_SCORE_OFFSET; one
 * bonus point (costing a score point, unless that leaves no point or no margin) for two tanks on adjacent hexes, the
 * second on a mountain. 0 for a pontoon or an astronef. */
int16_t ai_plan_shot_at(uint8_t *target, struct ai_plan *plan)
{
    int16_t hexes[SHOT_HEXES_BYTES / 2];
    int16_t found = 0, worth = ai_unit_value(target);
    uint16_t *own_flags = hex_flags;
    int16_t *const *ends = ai_graph_list_ends;
    uint8_t *const *neighbours = ai_graph_neighbours;
    uint8_t type = target[UNIT_TYPE];
    if (type == PONTOON || type == ASTRONEF)
        return 0;
    int16_t most_second = best_shooter_worth();
    int fire_zone = type <= TURRET, overlaid = 0;
    if (fire_zone) {
        ends = ai_graph_list_ends_2, neighbours = ai_graph_neighbours_2;
        if (!AI_SHORTCUTS) {
            build_overlay_graphs(target);
            hex_flags = own_flags;
            overlaid = 1;
        }
    }
    int16_t target_col = (int8_t)target[UNIT_COL], target_row = (int8_t)target[UNIT_ROW];
    hexes_within_3(target_col, target_row, hexes);
    for (int16_t n = 0; n < shooter_count; n++) {
        uint8_t *first = shooter_units[n];
        int16_t first_worth = ai_type_values[first[UNIT_TYPE]];
        int16_t most = (int16_t)(worth + first_worth + most_second - SHOT_SCORE_OFFSET);
        if (!first[UNIT_SHOTS] || cannot_win(most, shot_best_score))
            continue;
        uint8_t first_own[2];
        int first_moved = to_candidate_hex(first, n, first_own);
        if (first[UNIT_TYPE] != TURRET)
            search_from_unit(first, path_cost_map, path_from_map, ai_graph_list_ends, ai_graph_neighbours);
        int16_t *first_costs = path_cost_map;
        for (const int16_t *hex1 = hexes; hex1[0] >= 0; hex1 += HEX_PAIR_WORDS) {
            int32_t cost1 = shot_cost(first, first_costs, hex1);
            if (cost1 == NOT_FROM_HERE || (!cost1 && first_moved) || cost1 > (int16_t)(action_points - 2)
                || cannot_win((int16_t)(most - cost1), shot_best_score))
                continue;
            if (!(int16_t)in_shot_range(first, hex1[0], hex1[1], target_col, target_row))
                continue;
            if (fire_zone && !overlaid) {
                build_overlay_graphs(target);
                overlaid = 1;
            } else if (fire_zone) {
                hex_flags = hex_flags_scratch;
            }
            struct trial_move trial;
            int first_on_mountain = trial_move_to(&trial, first, hex1, ends, neighbours);
            for (int16_t m = 0; m < shooter_count; m++) {
                uint8_t *second = shooter_units[m];
                int16_t second_worth = ai_type_values[second[UNIT_TYPE]];
                if (second == first || !second[UNIT_SHOTS]
                    || cannot_win((int16_t)(worth + first_worth + second_worth - cost1 - SHOT_SCORE_OFFSET), shot_best_score))
                    continue;
                uint8_t second_own[2];
                int second_moved = to_candidate_hex(second, m, second_own);
                if (second[UNIT_TYPE] != TURRET)
                    search_from_unit(second, path_map_3, path_map_4, ends, neighbours);
                int16_t *second_costs = path_map_3;
                for (const int16_t *hex2 = hexes; hex2[0] >= 0; hex2 += HEX_PAIR_WORDS) {
                    int32_t cost2 = shot_cost(second, second_costs, hex2);
                    if (cost2 == NOT_FROM_HERE || (!cost2 && second_moved))
                        continue;
                    int16_t moves = (int16_t)(cost1 + cost2);
                    if (moves > (int16_t)(action_points - 2) || !(int16_t)in_shot_range(second, hex2[0], hex2[1], target_col, target_row))
                        continue;
                    int16_t bonus = 0, score = (int16_t)(worth + first_worth + second_worth - moves - SHOT_SCORE_OFFSET);
                    if (score < shot_best_score)
                        continue;
                    if (first_on_mountain && second[UNIT_TYPE] == TANK && (int16_t)hexes_adjacent(hex1[0], hex1[1], hex2[0], hex2[1])
                        && hex_has_mountain(hex2[0], hex2[1])) {
                        if (moves == (int16_t)(action_points - 2) || score == shot_best_score)
                            continue;
                        score--, bonus = 1;
                    }
                    found = 1;
                    shot_best_score = score;
                    record_pair_plan(plan, score, &trial, second, hex2, target, bonus);
                }
                if (second_moved)
                    back_from_candidate_hex(second, second_own);
            }
            trial_move_undo(&trial, ends, neighbours);
            if (fire_zone)
                hex_flags = own_flags;
        }
        if (first_moved)
            back_from_candidate_hex(first, first_own);
    }
    return found;
}

/* a unit the current player may plan against: an enemy's (owned, not ours, not allied), not carried, not an
 * astronef or a pontoon -- the filter ai_try_attack and ai_try_capture share */
static int enemy_target(const uint8_t *unit, int16_t player)
{
    uint8_t owner = unit[UNIT_OWNER], type = unit[UNIT_TYPE];
    return owner && owner != (uint16_t)player && !(unit[UNIT_FLAGS] & FLAG_CARRIED) && type != ASTRONEF && type != PONTOON
           && !alliance_matrix[player][owner];
}

/* a shortcut: 1 while the move graphs ai_try_capture built still match the board, from its return to the ai_try_attack that
 * follows it (ai_fight; its trial moves put the graphs back) */
static int16_t graphs_current;

/* $21696: a shot plan (shot_plan) against the best enemy unit -- at least two shooters (turrets included) and two
 * action points; every target but a destroyed turret, through ai_plan_shot_at with the move graphs built and
 * shot_best_score started low. 1 when a plan was made. */
int16_t ai_try_attack(void)
{
    int16_t player = current_player, found = 0;
    int graphs_built = AI_SHORTCUTS && graphs_current;
    graphs_current = 0;
    shooter_total = ai_find_shooters(player, &shooter_count, 1);
    if (shooter_total < 2 || action_points < SHOT_ACTION_POINTS)
        return 0;
    if (!graphs_built)
        ai_build_move_graphs();
    shot_best_score = (int16_t)PLAN_SCORE_LOW;
    shot_plan.bonus = 0;
    uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (!enemy_target(unit, player) || (unit[UNIT_TYPE] == TURRET && (unit[UNIT_FLAGS] & FLAG_DESTROYED)))
            continue;
        if (ai_plan_shot_at(unit, &shot_plan))
            found = 1;
    }
    return found;
}

/* $22BAC: a capture plan (capture_plan) of the best enemy unit -- at least two shooters (no turrets); never a
 * turret, and only a unit whose hex (and a barge's second hex) bears none of the other players' bits, through
 * ai_plan_capture with the move graphs built and capture_best_score started low. 1 when a plan was made. */
int16_t ai_try_capture(void)
{
    int16_t player = current_player, found = 0;
    graphs_current = 0;
    shooter_total = ai_find_shooters(player, &shooter_count, 0);
    if (shooter_total < 2)
        return 0;
    ai_build_move_graphs();
    graphs_current = 1;
    capture_best_score = (int16_t)PLAN_SCORE_LOW;
    capture_plan.bonus = 0;
    int16_t others = other_players_bits[player];
    uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = unit[UNIT_TYPE];
        if (!enemy_target(unit, player) || type == TURRET)
            continue;
        if (type == BARGE && !(int16_t)hex_flags_clear((int8_t)unit[UNIT_COL2], (int8_t)unit[UNIT_ROW2], others))
            continue;
        if (!(int16_t)hex_flags_clear((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW], others))
            continue;
        if (ai_plan_capture(unit, &capture_plan))
            found = 1;
    }
    return found;
}

/* ---- the plan executors: a unit moved along its shortest path, then the planned action ---- */

#define ROUTE_NEIGHBOURS    16000                /* the route's move graph on the back screen: list ends at its base, neighbours this far on */

/* the move graph for `mask` built on the back screen, and searched from hex `start` into the two maps */
static void search_on_back_screen(int16_t mask, int16_t *cost_map, int16_t *from_map, int16_t start)
{
    int16_t *list_end = (int16_t *)screen_back, *neighbours = (int16_t *)(screen_back + ROUTE_NEIGHBOURS);
    build_move_graph(mask, list_end, neighbours);
    path_search(cost_map, from_map, start, list_end, neighbours);
}

/* the route from hex `start` to hex `target` traced into path_cols / path_rows (as far as the action points go,
 * path_steps): searched on the back screen into path_map_3 (cost) / path_map_4 (from) */
static void trace_route(int16_t mask, int16_t start, int16_t target)
{
    search_on_back_screen(mask, path_map_3, path_map_4, start);
    trace_path(path_map_3, path_map_4, target, path_cols, path_rows, action_points);
}

/* AI_ACT_MOVE: the unit `steps` steps along path_cols / path_rows (both pointers after the operands, two words each);
 * returns ai_run_action's verdict */
static int16_t move_along_path(int16_t unit_no, int16_t steps)
{
    uint32_t cols = (uint32_t)(uintptr_t)path_cols, rows = (uint32_t)(uintptr_t)path_rows;
    const uint16_t move[] = {(uint16_t)unit_no, (uint16_t)steps, (uint16_t)(cols >> 16), (uint16_t)cols, (uint16_t)(rows >> 16),
                             (uint16_t)rows};
    return ai_run_action(AI_ACT_MOVE, move);
}

/* overlay_fire_zone for `enemy` when there is one that can shoot (a tank, super tank, boat or turret) */
static void overlay_if_it_shoots(const uint8_t *enemy)
{
    if (enemy && enemy[UNIT_TYPE] <= TURRET)
        overlay_fire_zone(enemy);
}

/* the unit routed from (from_col, from_row) to (to_col, to_row) and moved there (AI_ACT_MOVE); a carried unit is
 * first unloaded onto the route's first step (AI_ACT_UNLOAD) and routed again from where it now stands. Before each
 * route, `enemy`'s fire zone is overlaid (overlay_if_it_shoots; 0 for none) */
static void route_and_move(uint8_t *unit, const uint8_t *enemy, int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row)
{
    overlay_if_it_shoots(enemy);
    int16_t mask = type_block_mask(unit[UNIT_TYPE]);
    trace_route(mask, hex_number(from_col, from_row), hex_number(to_col, to_row));
    if (unit[UNIT_FLAGS] & FLAG_CARRIED) {
        const uint16_t unload[] = {be16(unit + UNIT_TRANSPORTER), (uint16_t)unit_number(unit), path_cols[1], path_rows[1]};
        ai_run_action(AI_ACT_UNLOAD, unload);
        overlay_if_it_shoots(enemy);
        trace_route(mask, hex_number((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]), hex_number(to_col, to_row));
    }
    move_along_path(unit_number(unit), path_steps);
}

/* $235C8 */
void ai_move_unit_to(uint8_t *unit, int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row)
{
    route_and_move(unit, 0, from_col, from_row, to_col, to_row);
}

/* $22566: ai_move_unit_to for a shot's second unit: the hexes that `enemy`'s loss would open at its exact range (when
 * it can shoot; overlay_fire_zone) may be entered, the manual's Second Arrival rule. The hex flags put back after and
 * the tide redrawn */
void ai_move_avoiding_fire(uint8_t *unit, const uint8_t *enemy, int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row)
{
    uint16_t *flags = hex_flags;
    route_and_move(unit, enemy, from_col, from_row, to_col, to_row);
    hex_flags = flags;
    apply_tide_to_board();
}

/* the plan's first (or second) unit moved from its set-out hex to its planned hex */
static void plan_move(const struct ai_plan *plan, int second)
{
    if (second)
        ai_move_unit_to(plan->unit2, plan->from2_col, plan->from2_row, plan->col2, plan->row2);
    else
        ai_move_unit_to(plan->unit, plan->from_col, plan->from_row, plan->col, plan->row);
}

/* the plan's leftover points spent one by one (bonus times; the word counted down to -1) */
static void spend_plan_points(struct ai_plan *plan)
{
    for (;;) {
        int16_t left = plan->bonus;
        plan->bonus = (int16_t)(left - 1);
        if (!left)
            return;
        spend_action_point();
    }
}

/* $21454: the plan's unit moved next to its astronef (target), which takes it aboard (AI_ACT_LOAD) */
void ai_exec_board_astronef(struct ai_plan *plan)
{
    plan_move(plan, 0);
    const uint16_t load[] = {(uint16_t)plan->target, (uint16_t)plan->col, (uint16_t)plan->row};
    ai_run_action(AI_ACT_LOAD, load);
}

/* $224B6: a shot plan carried out: the first shooter moved into place, the second by ai_move_avoiding_fire,
 * both fire at the target (AI_ACT_FIRE), then the plan's leftover points spent */
void ai_exec_fire(struct ai_plan *plan)
{
    const uint8_t *target = unit_record_at(plan->target);
    plan_move(plan, 0);
    ai_move_avoiding_fire(plan->unit2, target, plan->from2_col, plan->from2_row, plan->col2, plan->row2);
    const uint16_t fire[] = {(uint16_t)(int8_t)target[UNIT_COL], (uint16_t)(int8_t)target[UNIT_ROW], (uint16_t)unit_number(plan->unit),
                             (uint16_t)unit_number(plan->unit2)};
    ai_run_action(AI_ACT_FIRE, fire);
    spend_plan_points(plan);
}

/* $23550: a capture plan carried out: both units moved into place, the target taken over by the current player
 * (AI_ACT_TAKE_OVER, in the first unit's slot), then the plan's leftover points spent */
void ai_exec_capture(struct ai_plan *plan)
{
    plan_move(plan, 0);
    plan_move(plan, 1);
    const uint16_t take_over[] = {(uint16_t)plan->target, (uint16_t)current_player, plan->unit[UNIT_SLOT]};
    ai_run_action(AI_ACT_TAKE_OVER, take_over);
    spend_plan_points(plan);
}

/* $239C8: an astronef capture plan carried out: the unit moved into place, then AI_ACT_CAPTURE_ASTRONEF naming the
 * plan's unit as the astronef, the current player as the new owner and the target's slot as the loser */
void ai_exec_astronef_capture(struct ai_plan *plan)
{
    plan_move(plan, 0);
    const uint16_t capture[] = {(uint16_t)unit_number(plan->unit), (uint16_t)current_player, unit_record_at(plan->target)[UNIT_SLOT]};
    ai_run_action(AI_ACT_CAPTURE_ASTRONEF, capture);
}

/* ---- the AI's single steps: a tank stepping aside off a mountain pair, stranded units walking free, ore loaded ---- */

#define ASTRONEF_RING_BYTES 80                   /* ai_astronefs_load_ore's frame: unit_neighbour_hexes' {col, row} words */

/* the unit stepped one hex, from its own to (col, row) (AI_ACT_MOVE along path_cols / path_rows' first two bytes) */
static void step_unit_to(const uint8_t *unit, int16_t unit_no, int16_t col, int16_t row)
{
    path_cols[0] = unit[UNIT_COL];
    path_cols[1] = (uint8_t)col;
    path_rows[0] = unit[UNIT_ROW];
    path_rows[1] = (uint8_t)row;
    move_along_path(unit_no, 1);
}

/* the first direction from (col, row), 0 up, whose step is on the board and open to a unit of `type`
 * (type_block_mask) and, with `test`, passes it too; its hex into *to_col / *to_row. 0 if none */
static int open_step(int16_t col, int16_t row, uint8_t type, int16_t *to_col, int16_t *to_row, int (*test)(int16_t, int16_t, int16_t, int16_t))
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!hex_step_on_board(col, row, dir))
            continue;
        *to_col = col, *to_row = row;
        hex_step(to_col, to_row, dir);
        if (!hex_flags_clear(*to_col, *to_row, type_block_mask(type)))
            continue;
        if (!test || test(col, row, *to_col, *to_row))
            return 1;
    }
    return 0;
}

/* open_step's test for ai_step_aside: the step is not onto a mountain next to another of the player's mountain
 * tanks -- asked with the unit's own hex emptied on the unit map */
static int not_by_mountain_tank(int16_t col, int16_t row, int16_t to_col, int16_t to_row)
{
    uint8_t *own = &unit_map[board_index(col, row)];
    uint8_t occupant = *own;
    *own = 0;
    int lands_by_mountain_tank = hex_has_mountain(to_col, to_row) && has_adjacent_mountain_tank(to_col, to_row, current_player);
    *own = occupant;
    return !lands_by_mountain_tank;
}

/* $228CC: the unit steps to its first neighbour (direction 0 up) that is on the board, open to it (its type's barred
 * bits, the other players' zones, off-board halves, occupied) and not a mountain next to another of the player's
 * mountain tanks -- asked with the unit's own hex emptied on the unit map. 1 if it stepped */
int16_t ai_step_aside(uint8_t *unit)
{
    int16_t col = (int8_t)unit[UNIT_COL], row = (int8_t)unit[UNIT_ROW], to_col, to_row;
    if (!open_step(col, row, unit[UNIT_TYPE], &to_col, &to_row, not_by_mountain_tank))
        return 0;
    step_unit_to(unit, unit_number(unit), to_col, to_row);
    return 1;
}

/* $22818: while action points last (computer_view_update first, each round): the first of the player's tanks on a
 * mountain next to another of its mountain tanks -- that one steps aside, else this one; a step starts the search
 * again. Ends when no pair is found or neither could step */
void ai_split_mountain_tanks(void)
{
restart:
    computer_view_update();
    if (action_points <= 0)
        return;
    int16_t player = current_player;
    uint8_t *unit = unit_first;
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (unit[UNIT_OWNER] != (uint16_t)player || unit[UNIT_TYPE] != TANK)
            continue;
        int16_t col = (int8_t)unit[UNIT_COL], row = (int8_t)unit[UNIT_ROW];
        if (!hex_has_mountain(col, row))
            continue;
        int16_t neighbour = has_adjacent_mountain_tank(col, row, player);
        if (!neighbour)
            continue;
        if (ai_step_aside(unit_record_at(neighbour)) || ai_step_aside(unit))
            goto restart;
    }
}

/* the hex_flags bits that keep ore out of the current player's reach: the other players' zones and a tank's barred
 * bits (the original reads unit_terrain_masks[TANK] as its own word, $290F0) */
static uint16_t ore_block_mask(void)
{
    return (uint16_t)(other_players_bits[current_player] | unit_terrain_masks[TANK]);
}

/* $214F6: each astronef of the players (player_astronef 1..num_players) the current player owns loads the ore on the
 * hexes around it (unit_neighbour_hexes, all) whose flags let ore through (ore_block_mask): AI_ACT_LOAD, then
 * computer_view_update; 0 as soon as the points are spent, else 1 if any was loaded */
int16_t ai_astronefs_load_ore(void)
{
    int16_t mask = (int16_t)ore_block_mask();
    int16_t loaded = 0;
    for (int16_t p = 1; p <= num_players; p++) {
        const uint8_t *astronef = unit_record_at(player_astronef[p]);
        if (astronef[UNIT_OWNER] != (uint16_t)current_player)
            continue;
        int16_t ring[ASTRONEF_RING_BYTES / 2];
        unit_neighbour_hexes(astronef, ring, 1);
        for (const int16_t *hex = ring; hex[0] >= 0; hex += HEX_PAIR_WORDS) {
            int16_t col = hex[0], row = hex[1];
            if (unit_map[board_index(col, row)] < ORE_FIRST || !hex_flags_clear(col, row, mask))
                continue;
            loaded = 1;
            const uint16_t load[] = {(uint16_t)player_astronef[p], (uint16_t)col, (uint16_t)row};
            ai_run_action(AI_ACT_LOAD, load);
            computer_view_update();
            if (!action_points)
                return 0;
        }
    }
    return loaded;
}

/* $20ACC: while action points last, each of the player's stuck units (FLAG_STUCK; not an astronef or a turret)
 * standing on its unit-map hex, whose terrain suits it but which lies in another player's zone, steps to its first
 * neighbour on the board open to it; then the tide is redrawn and the stuck flags recomputed */
void ai_free_stranded(void)
{
    uint8_t *unit = unit_first;
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT && action_points > 0; unit_no++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = unit[UNIT_TYPE];
        int16_t player = current_player;
        if (unit[UNIT_OWNER] != (uint16_t)player || type == ASTRONEF || type == TURRET || !(unit[UNIT_FLAGS] & FLAG_STUCK))
            continue;
        int16_t col = (int8_t)unit[UNIT_COL], row = (int8_t)unit[UNIT_ROW], to_col, to_row;
        if (unit_map[board_index(col, row)] != (uint16_t)unit_no || !hex_flags_clear(col, row, (int16_t)unit_terrain_masks[type])
            || hex_flags_clear(col, row, other_players_bits[player]))
            continue;
        if (open_step(col, row, type, &to_col, &to_row, 0))
            step_unit_to(unit, unit_no, to_col, to_row);
    }
    apply_tide_to_board();
    update_unit_stuck_flags(current_player);
}

/* ---- the units gathering at the astronefs before take-off ---- */

#ifdef FMP_PINNED
#define ASTRONEF_HEXES_BYTES 192                 /* ai_return_to_astronefs' frame: the hexes around the astronefs */
#define ASTRONEF_OF_HEX_BYTES 96                 /* ...and the astronef of each (a word per hex) */
#else
/* THE RELEASE'S (STATUS.md, "Known bugs fixed", 7): room for every astronef a player can own. A ring is a turret's
 * neighbours but the astronef's hex, for each of its turrets (unit_neighbour_hexes with all = 1): 15 hexes, so the
 * original's 48 held three astronefs, and a player owning all four overran the frame and its return address */
#define ASTRONEF_RING_HEXES (TURRETS_PER_ASTRONEF * (HEX_DIRECTIONS - 1))
#define ASTRONEF_LIST_HEXES (MAX_PLAYERS * ASTRONEF_RING_HEXES)
#define ASTRONEF_HEXES_BYTES ((ASTRONEF_LIST_HEXES + 1) * HEX_PAIR_WORDS * 2)   /* the pairs and the terminator */
#define ASTRONEF_OF_HEX_BYTES (ASTRONEF_LIST_HEXES * 2)
#endif
#define CLOSE_IN_WORST      (-2)                 /* mode 1 moves a unit only when its best score is below this */
#define ORE_CARRIERS(type)  ((type) == BARGE || (type) == CRAB || (type) == LAYER)

/* $210A4: for each of the player's free units (not a turret or an astronef, neither carried nor stuck), the
 * cheapest of the -1-terminated hexes (each next to the astronef of the parallel word list) from its hex -- a
 * barge's from either of its two. Mode 0 keeps, across all units, the best (highest -cost, carriers +2 per ore
 * aboard) reachable with the points left, in the plan, and returns 1 if any was. Mode 1 takes each unit one step
 * towards its own best (a tank not onto a mountain next to another of the player's mountain tanks; only a score
 * below CLOSE_IN_WORST, i.e. a cost of 3 or more), the view and the move graphs redone after each; it returns 0
 * as soon as the points are spent, else 1 if any unit stepped. */
int16_t ai_choose_astronef_move(struct ai_plan *plan, const int16_t *hexes, const int16_t *astronefs, int16_t mode)
{
    int16_t open = 0, best = (int16_t)PLAN_SCORE_LOW, chose = 0;
    int16_t *cost_map = path_cost_map, *barge_map = path_map_3;
    uint8_t *unit = unit_first;
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = unit[UNIT_TYPE];
        if (unit[UNIT_OWNER] != (uint16_t)current_player || type == TURRET || type == ASTRONEF || unit[UNIT_FLAGS] & (FLAG_STUCK | FLAG_CARRIED))
            continue;
        if (mode)
            open = 0, best = (int16_t)PLAN_SCORE_LOW;
        int16_t class = move_class_of_type[type], most = mode ? COST_UNREACHED : TURN_REACH;
        search_graph(most, cost_map, path_from_map, hex_number((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]), ai_graph_list_ends,
                     ai_graph_neighbours, class);
        if (type == BARGE)
            search_graph(most, barge_map, path_map_4, hex_number((int8_t)unit[UNIT_COL2], (int8_t)unit[UNIT_ROW2]), ai_graph_list_ends,
                         ai_graph_neighbours, class);
        const int16_t *astronef = astronefs;
        for (const int16_t *hex = hexes; hex[0] >= 0; hex += HEX_PAIR_WORDS, astronef++) {
            int16_t col = hex[0], row = hex[1];
            int16_t from_col = (int8_t)unit[UNIT_COL], from_row = (int8_t)unit[UNIT_ROW];
            int16_t cost = cost_map[board_index(col, row)];
            if (type == BARGE) {
                int16_t from_rear = barge_map[board_index(col, row)];
                if (from_rear < cost)
                    cost = from_rear, from_col = (int8_t)unit[UNIT_COL2], from_row = (int8_t)unit[UNIT_ROW2];
            }
            if (mode ? cost >= COST_UNREACHED : cost > (int16_t)(action_points - 1))
                continue;
            int16_t score = (int16_t)-cost;
            if (!mode) {
                chose = 1;
                if (ORE_CARRIERS(type))
                    score = (int16_t)(score + (int16_t)(count_ore_aboard(unit) * 2));
            } else if (type == TANK && hex_has_mountain(col, row)) {
                uint8_t *from = &unit_map[board_index(from_col, from_row)];
                uint8_t occupant = *from;
                *from = 0;
                if (has_adjacent_mountain_tank(col, row, unit[UNIT_OWNER]))
                    score = (int16_t)PLAN_SCORE_LOW;
                else
                    open = 1;
                *from = occupant;
            } else {
                open = 1;
            }
            if (score <= best)
                continue;
            best = score;
            plan->score = score;
            plan->unit = unit;
            plan->col = col, plan->row = row;
            plan->target = *astronef;
            plan->from_col = from_col, plan->from_row = from_row;
        }
        if (!mode || !open || best >= CLOSE_IN_WORST)
            continue;
        chose = 1;
        search_graph(COST_UNREACHED, cost_map, path_from_map, hex_number(plan->from_col, plan->from_row), ai_graph_list_ends,
                     ai_graph_neighbours, class);
        trace_path(cost_map, path_from_map, hex_number(plan->col, plan->row), path_cols, path_rows, 1);
        move_along_path(unit_no, 1);
        computer_view_update();
        ai_build_move_graphs();
        if (action_points <= 0)
            return 0;
    }
    return chose;
}

/* $20FAC: the hexes around each astronef the current player owns (player_astronef 1..num_players) become targets.
 * Mode 0: while points last and a unit is found, the best-placed unit boards (ai_exec_board_astronef), the view
 * redone each round; otherwise every unit closes in a step at a time (ai_choose_astronef_move's mode 1). Nothing when
 * the list is empty. With no astronef owned the original never wrote the list: its first word is whatever the frame
 * held (the pinned builds keep that; the release starts the list empty). */
void ai_return_to_astronefs(int16_t mode)
{
    struct ai_plan plan;
    int16_t astronef_of_hex[ASTRONEF_OF_HEX_BYTES / 2];
    int16_t hexes[ASTRONEF_HEXES_BYTES / 2];
    int16_t *ring = hexes, *astronef_at = astronef_of_hex;
#ifndef FMP_PINNED
    hexes[0] = (int16_t)HEX_LIST_END;            /* a fix (STATUS.md, "Known bugs fixed", 17): an empty list when no
                                                  * astronef is listed, not whatever the frame held */
#endif
    for (int16_t p = 1; p <= num_players; p++) {
        int16_t astronef_no = player_astronef[p];
        const uint8_t *astronef = unit_record_at(astronef_no);
        if (astronef[UNIT_OWNER] != (uint16_t)current_player)
            continue;
        unit_neighbour_hexes(astronef, ring, 1);   /* each ring written over the last one's terminator */
        for (; ring[0] >= 0; ring += HEX_PAIR_WORDS)
            *astronef_at++ = astronef_no;
    }
    if (hexes[0] == (int16_t)HEX_LIST_END)
        return;
    int16_t found = 1;
    if (!mode) {
        while (action_points > 0 && found) {
#ifndef FMP_PINNED
            int16_t points_before = action_points;
#endif
            ai_build_move_graphs();
            found = ai_choose_astronef_move(&plan, hexes, astronef_of_hex, 0);
            if (found)
                ai_exec_board_astronef(&plan);
            computer_view_update();
#ifndef FMP_PINNED
            /* a fix (STATUS.md, "Known bugs fixed", 16): a load the astronef refuses spends nothing, the unit stays
             * beside it at cost 0, and the original chose it again for ever; a round that spends no point ends it */
            if (found && action_points == points_before)
                break;
#endif
        }
        return;
    }
    ai_build_move_graphs();
    while (action_points > 0 && found) {
        found = ai_choose_astronef_move(&plan, hexes, astronef_of_hex, 1);
        computer_view_update();
        ai_build_move_graphs();
    }
}

/* ---- a weather layer's errand: ore fetched, then a unit built from it ---- */

#define NO_ROUTE            (-1)                 /* ai_layer_fetch_and_build's verdict when the ore is out of reach */

/* $207B6: the current player's weather layer errand (its list's AI_ORE_RUN entry {layer, ore col, ore row, loaded},
 * else a new one from ai_plan_ore_run, else ai_list_changed). Dropped at once when the layer is no longer the
 * player's, is stuck, or -- the ore not yet aboard -- the ore is gone or now out of reach (ore_block_mask). Then,
 * while points last: not loaded, the layer moves towards the hex next to the ore its route reaches cheapest
 * (AI_ACT_MOVE) and, once beside it, loads it (AI_ACT_LOAD, the entry marked loaded); loaded, it builds a unit of
 * `build_type` (CRAB or TANK, when the reserve has one: AI_ACT_BUILD on the ore's hex) and the entry is dropped --
 * else ai_command_done drops the list's first entry and the loop goes round again (with no points spent: the
 * original runs on through the list's entries). An errand out of reach flags ai_list_changed. */
void ai_layer_fetch_and_build(int16_t build_type)
{
    uint8_t *list = ai_commands[current_player];
    uint8_t *entry = find_ai_command(list, AI_ORE_RUN);
    if (!entry) {
        entry = ai_plan_ore_run(list);
        if (!entry)
            ai_list_changed = 1;
    }
    uint8_t *errand = entry;
    if (!entry)
        return;
    int16_t layer_no = entry[ORE_RUN_LAYER], ore_col = entry[ORE_RUN_COL], ore_row = entry[ORE_RUN_ROW];
    int16_t loaded = entry[ORE_RUN_LOADED];
    const uint8_t *layer = unit_record_at(layer_no);
    uint16_t ore_flags = hex_flags[board_index(ore_col, ore_row)];
    if (layer[UNIT_OWNER] != (uint16_t)current_player || (!loaded && unit_map[board_index(ore_col, ore_row)] < ORE_FIRST)
        || (!loaded && (ore_flags & ore_block_mask())) || layer[UNIT_FLAGS] & FLAG_STUCK) {
        drop_first_ai_command(errand);           /* the errand's own entry: over */
        return;
    }
    int16_t mask = type_block_mask(layer[UNIT_TYPE]);
    do {
        if (loaded) {
            if ((build_type == CRAB && reserve_has_crab) || (build_type == TANK && reserve_has_tank)) {
                const uint16_t build[] = {(uint16_t)layer_no, (uint16_t)ore_col, (uint16_t)ore_row, (uint16_t)build_type};
                ai_run_action(AI_ACT_BUILD, build);
                drop_first_ai_command(errand);
                errand = 0;
            } else {
                ai_command_done(errand);
            }
            continue;
        }
        int16_t *cost_map = path_cost_map, *from_map = path_from_map;
        search_on_back_screen(mask, cost_map, from_map, hex_number((int8_t)layer[UNIT_COL], (int8_t)layer[UNIT_ROW]));
        int16_t beside[NEIGHBOUR_LIST_BYTES / 2], best_hex[HEX_PAIR_WORDS];
        neighbour_list(ore_col, ore_row, beside);
        int16_t cost = min_cost_hex(cost_map, beside, best_hex);
        if (!cost) {                             /* beside the ore: load it */
            const uint16_t load[] = {(uint16_t)layer_no, (uint16_t)ore_col, (uint16_t)ore_row};
            if (ai_run_action(AI_ACT_LOAD, load)) {
                errand[ORE_RUN_LOADED] = 1;
                loaded = 1;
            } else {
                errand = 0;
            }
            continue;
        }
        int16_t moved = NO_ROUTE;
        if (cost < COST_UNREACHED) {
            trace_path(cost_map, from_map, hex_number(best_hex[0], best_hex[1]), path_cols, path_rows, action_points);
            moved = move_along_path(layer_no, path_steps);
        }
        if (!moved) {
            errand = 0;
        } else if (moved == NO_ROUTE) {
            errand = 0;
            ai_list_changed = 1;
        }
    } while (action_points > 0 && errand);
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

/* the move graph of a carrier's type built on (list_end, slots), and searched from its hex into path_cost_map /
 * path_from_map (a barge's second hex too, into path_map_3 / path_map_4) */
static void search_from_carrier(const uint8_t *carrier, int16_t mask, int16_t *list_end, int16_t *slots)
{
    build_move_graph(mask, list_end, slots);
    path_search(path_cost_map, path_from_map, hex_number((int8_t)carrier[UNIT_COL], (int8_t)carrier[UNIT_ROW]), list_end, slots);
    if (carrier[UNIT_TYPE] == BARGE)
        path_search(path_map_3, path_map_4, hex_number((int8_t)carrier[UNIT_COL2], (int8_t)carrier[UNIT_ROW2]), list_end, slots);
}

/* the cheapest reached hex of `hexes` (into best_hex) on the carrier's cost map, or on its second map for a barge
 * when that is strictly cheaper; *cost_map / *from_map = the maps it was found on. Returns its cost. */
static int16_t carrier_min_cost(const uint8_t *carrier, const int16_t *hexes, int16_t *best_hex, int16_t *best_hex2, int16_t **cost_map,
                                int16_t **from_map)
{
    int16_t cost = min_cost_hex(path_cost_map, hexes, best_hex);
    *cost_map = path_cost_map;
    *from_map = path_from_map;
    if (carrier[UNIT_TYPE] == BARGE) {
        int16_t cost2 = min_cost_hex(path_map_3, hexes, best_hex2);
        if (cost2 < cost) {
            *cost_map = path_map_3;
            *from_map = path_map_4;
            cost = cost2;
            best_hex[0] = best_hex2[0], best_hex[1] = best_hex2[1];   /* the original's move.l of the (col, row) pair */
        }
    }
    return cost;
}

/* $23CB0: a new ore haul for the current player (it must own an astronef): among its carriers (ai_find_carriers),
 * for each astronef it owns, either a full carrier on the board heading home (the nearest by hex distance) or a
 * carrier -- an astronef passenger or a carried one tried from the hex it would be put down on -- going to a hex
 * beside some reachable ore, by path cost + the ore's distance from the astronef (the first of equals kept; a
 * carried barge's ore within HAUL_NEAR_COST is skipped -- a carried crab's is not). The winner's path is traced each
 * time one improves. A winner still aboard is first put down on its path's next hex (AI_ACT_UNLOAD,
 * AI_ACT_PLACE_BARGE for a barge). Appends {carrier, astronef, ore col, ore row, home col, home row, loaded} -- the
 * home hex being the LAST owned astronef's, as the original keeps it -- and returns the entry; 0 when there is no
 * astronef, carrier or haul. */
uint8_t *ai_plan_ore_haul(uint8_t *list)
{
    int16_t ore_hexes[ORE_HEXES_MAX * HEX_PAIR_WORDS], beside[NEIGHBOUR_LIST_BYTES / 2];
    int16_t best_hex[HEX_PAIR_WORDS], best_hex2[HEX_PAIR_WORDS];
    int16_t ore_count = list_ore_hexes(ore_hexes), player = current_player;
    int16_t players = num_players, astronef_no = 0;   /* first a flag (owns one), later the winner's astronef */
    for (int16_t n = 1; n <= players && !astronef_no; n++)
        if (unit_record_at(player_astronef[n])[UNIT_OWNER] == (uint16_t)player)
            astronef_no = 1;
    if (!astronef_no)
        return 0;
    int16_t loaded = 0, entries;
    if (!ai_find_carriers(player, &entries))
        return 0;
    int16_t best_cost = HAUL_NO_COST, best = -1;
    int16_t home_col = 0, home_row = 0, ore_col = 0, ore_row = 0;
    for (int16_t n = 1; n <= players; n++) {
        int16_t candidate_astronef = player_astronef[n];
        const uint8_t *astronef = unit_record_at(candidate_astronef);
        if (astronef[UNIT_OWNER] != (uint16_t)player)
            continue;
        home_col = (int8_t)astronef[UNIT_COL];
        home_row = (int8_t)astronef[UNIT_ROW];
        for (int16_t i = 0; i < entries; i++) {               /* full carriers on the board: straight home */
            const uint8_t *carrier = shooter_units[i];
            if (shooter_cols[i] >= 0 || !transporter_full(carrier))
                continue;
            int16_t distance = hex_distance(home_col, home_row, (int8_t)carrier[UNIT_COL], (int8_t)carrier[UNIT_ROW]);
            if (distance < best_cost) {
                best_cost = distance;
                ore_col = ore_row = -1;
                best = i;
                loaded = 1;
                astronef_no = candidate_astronef;
            }
        }
        for (int16_t i = 0; i < entries; i++) {               /* every carrier to the ore */
            uint8_t *carrier = shooter_units[i];
            int put_down = shooter_cols[i] >= 0;
            if (put_down)
                move_unit_temp(carrier, i);
            search_from_carrier(carrier, type_block_mask(carrier[UNIT_TYPE]), ai_graph_list_ends[0], (int16_t *)ai_graph_neighbours[0]);
            const int16_t *ore = ore_hexes;
            for (int16_t k = 0; k < ore_count; k++, ore += HEX_PAIR_WORDS) {
                neighbour_list(ore[0], ore[1], beside);
                int16_t *cost_map, *from_map;
                int16_t cost = carrier_min_cost(carrier, beside, best_hex, best_hex2, &cost_map, &from_map);
                if (put_down && carrier[UNIT_TYPE] == BARGE && cost < HAUL_NEAR_COST)
                    cost = HAUL_NOT_WORTH;
                if (cost >= COST_UNREACHED)
                    continue;
                int16_t distance = hex_distance(home_col, home_row, ore[0], ore[1]);
                if ((int16_t)(distance + cost) >= best_cost)
                    continue;
                best_cost = (int16_t)(distance + cost);
                ore_col = ore[0];
                ore_row = ore[1];
                best = i;
                loaded = 0;
                astronef_no = candidate_astronef;
                int16_t steps = action_points;
                if (carrier[UNIT_TYPE] == BARGE && steps < BARGE_MIN_STEPS)
                    steps = BARGE_MIN_STEPS;
                trace_path(cost_map, from_map, hex_number(best_hex[0], best_hex[1]), path_cols, path_rows, steps);
            }
            if (put_down)
                restore_unit_pos(carrier);
        }
    }
    if (best < 0)
        return 0;
    const uint8_t *carrier = shooter_units[best];
    int16_t carrier_no = unit_number(carrier);
    if (!loaded && shooter_cols[best] >= 0) {               /* put down on the path's next hex first */
        uint16_t transporter = be16(carrier + UNIT_TRANSPORTER);
        if (carrier[UNIT_TYPE] == BARGE) {
            const uint16_t place[] = {transporter, (uint16_t)carrier_no, path_cols[1], path_rows[1], path_cols[2], path_rows[2]};
            ai_run_action(AI_ACT_PLACE_BARGE, place);
        } else {
            const uint16_t unload[] = {transporter, (uint16_t)carrier_no, path_cols[1], path_rows[1]};
            ai_run_action(AI_ACT_UNLOAD, unload);
        }
    }
    const uint16_t haul[] = {(uint16_t)carrier_no, (uint16_t)astronef_no, (uint16_t)ore_col, (uint16_t)ore_row, (uint16_t)home_col,
                             (uint16_t)home_row, (uint16_t)loaded};
    return append_ai_command(list, AI_ORE_HAUL, haul);
}

/* the haul entry no longer holds: its carrier or astronef not the player's; the ore (not yet aboard) gone or out of
 * reach (ore_block_mask); or the carrier stuck while carried by another unit than the astronef */
static int haul_broken(const uint8_t *haul, int16_t player)
{
    const uint8_t *carrier = unit_record_at(haul[HAUL_CARRIER]);
    int16_t astronef_no = haul[HAUL_ASTRONEF], ore_col = haul[HAUL_ORE_COL], ore_row = haul[HAUL_ORE_ROW];
    if (carrier[UNIT_OWNER] != (uint16_t)player || unit_record_at(astronef_no)[UNIT_OWNER] != (uint16_t)player)
        return 1;
    if (!haul[HAUL_LOADED]) {
        if (unit_map[hex_number(ore_col, ore_row)] < ORE_FIRST)
            return 1;
        if (hex_flags[board_index(ore_col, ore_row)] & ore_block_mask())
            return 1;
    }
    return (carrier[UNIT_FLAGS] & FLAG_STUCK) && (int16_t)be16(carrier + UNIT_TRANSPORTER) != astronef_no;
}

/* $2416E: the current player's ore haul carried on (its list's AI_ORE_HAUL entry, else a new one from
 * ai_plan_ore_haul, else ai_haul_stop) while points last: dropped when it no longer holds (haul_broken). Not loaded,
 * the carrier moves towards the hex beside the ore its route reaches cheapest and, once there, loads it (the entry
 * marked loaded; a refusal drops it). Loaded and full, it heads for a hex by its astronef's intact turrets and, once
 * there, the astronef takes the load (AI_ACT_LOAD; the entry dropped when it does); out of reach, ai_best_target picks
 * a hex towards it and the move ends the haul (ai_haul_stop). Loaded but no longer full: dropped, the view updated,
 * and a new haul planned. A move that fails ends the step; one out of reach also sets ai_haul_stop. */
void ai_ore_haul_step(void)
{
    int16_t hexes[NEIGHBOUR_LIST_BYTES / 2], best_hex[HEX_PAIR_WORDS], best_hex2[HEX_PAIR_WORDS];
    int16_t player = current_player;
    uint8_t *haul = find_ai_command(ai_commands[player], AI_ORE_HAUL);
    for (;;) {
        if (!haul) {
            haul = ai_plan_ore_haul(ai_commands[current_player]);
            if (!haul) {
                ai_haul_stop = 1;
                return;
            }
        }
        player = current_player;
        int16_t carrier_no = haul[HAUL_CARRIER], astronef_no = haul[HAUL_ASTRONEF];
        int16_t ore_col = haul[HAUL_ORE_COL], ore_row = haul[HAUL_ORE_ROW];
        int16_t loaded = haul[HAUL_LOADED];
        const uint8_t *carrier = unit_record_at(carrier_no);
        if (haul_broken(haul, player)) {
            drop_first_ai_command(haul);
            return;
        }
        int16_t mask = type_block_mask(carrier[UNIT_TYPE]);
        int replan = 0;
        do {
            search_from_carrier(carrier, mask, (int16_t *)screen_back, (int16_t *)(screen_back + ROUTE_NEIGHBOURS));
            if (loaded) {
                if (!transporter_full(carrier)) {
                    replan = 1;
                    break;
                }
                unit_neighbour_hexes(unit_record_at(astronef_no), hexes, 1);
            } else {
                neighbour_list(ore_col, ore_row, hexes);
            }
            if ((uint16_t)hexes[0] == HEX_LIST_END) {
                drop_first_ai_command(haul);
                return;
            }
            int16_t *cost_map, *from_map;
            int16_t cost = carrier_min_cost(carrier, hexes, best_hex, best_hex2, &cost_map, &from_map);
            if (!cost) {
                if (loaded) {                                 /* home: the astronef takes the load */
                    const uint16_t load[] = {(uint16_t)astronef_no, (uint16_t)best_hex[0], (uint16_t)best_hex[1]};
                    if (ai_run_action(AI_ACT_LOAD, load))
                        drop_first_ai_command(haul);
                    return;
                }
                const uint16_t load[] = {(uint16_t)carrier_no, (uint16_t)ore_col, (uint16_t)ore_row};
                if (!ai_run_action(AI_ACT_LOAD, load)) {
                    drop_first_ai_command(haul);
                    return;
                }
                haul[HAUL_LOADED] = 1;
                loaded = 1;
                continue;
            }
            const int16_t *target = best_hex;
            int16_t moved = ACTION_FAILED;
            if (cost >= COST_UNREACHED) {
                if (!loaded) {
                    target = 0;
                } else {
                    int16_t reach = ai_best_target(cost_map, hexes, best_hex, best_hex2);   /* called before the distance, as the original */
                    if (reach >= hex_distance(best_hex[0], best_hex[1], best_hex2[0], best_hex2[1]))
                        target = 0;
                    else
                        target = best_hex2;                   /* the move's verdict is ignored: the haul ends */
                }
            }
            if (target) {
                trace_path(cost_map, from_map, hex_number(target[0], target[1]), path_cols, path_rows, action_points);
                int16_t verdict = move_along_path(carrier_no, path_steps);
                if (target == best_hex)
                    moved = verdict;
            }
            if (!moved)
                return;
            if (moved == ACTION_FAILED) {
                ai_haul_stop = 1;
                return;
            }
        } while (action_points > 0);
        if (!replan)
            return;                                           /* the points ran out */
        drop_first_ai_command(haul);                          /* loaded but no longer full: a new haul */
        computer_view_update();
        haul = 0;
    }
}
