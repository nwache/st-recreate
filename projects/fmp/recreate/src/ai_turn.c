/* The computer's landing, deployment and turn, native (batch 154): landing_site_taken, nearby_site_taken,
 * orient_astronef, computer_deploy, computer_choose_landing, ai_rebuild_turrets, computer_turn. The AI's tactics it
 * calls are still on the image model (LEGACY_IMAGE, plans and lists by address). Verified on target by
 * atari/splice/test_splice.py (gen_misc.py, gen_batch6, 39, 76, 78, 97 and 120). */
#include "machine.h"
#include "cargo.h"
#include "hex.h"
#include "players.h"
#include "panels.h"
#include "ai_script.h"
#include "arith.h"
#include "misc.h"
#include "sound.h"
#include "tos.h"
#include "units.h"
#include "cursor.h"
#include "scores.h"
#include "menu.h"
#include "screen.h"
#include "fmp_at.h"

/* per landing site, the sites too close to land beside it, a bit each */
FMP_AT(0x29780) const uint16_t site_conflicts[LANDING_SITES] = {0, 20, 10, 36, 66, 136, 272, 544, 1088, 4224, 2304, 5120, 2560, 0, 0};
/* the deployment file's name, its two digits the site's (computer_deploy writes them) */
FMP_AT(0x29e26) char deploy_file_name[] = "deploi00.dep";
/* per computer kind, the unit-value table ai_unit_values points at (a word per unit type 0..9, then an ore item's) ... */
FMP_AT(0x29e66) const int16_t ai_kind_unit_values[AI_KINDS][AI_KIND_UNIT_VALUE_WORDS] = {
    {0, 10, 40, 15, 30, 12, 20, 25, 10, 0, 5},
    {0, 5, 40, 17, 30, 12, 20, 25, 10, 0, 5},
    {0, 5, 40, 17, 30, 12, 20, 25, 10, 0, 5},
    {0, 10, 40, 15, 80, 12, 20, 25, 10, 0, 15},
    {0, 10, 80, 15, 30, 12, 20, 60, 10, 0, 15},
    {0, 10, 40, 15, 30, 12, 20, 25, 10, 0, 5},
    {0, 10, 40, 15, 30, 12, 20, 25, 10, 0, 5},
};
/* ...and the type-value table ai_type_values points at */
FMP_AT(0x29f00) const int16_t ai_kind_type_values[AI_KINDS][AI_KIND_TYPE_VALUE_WORDS] = {
    {0, 0, -10, 0, 0},
    {0, -5, -10, 0, 0},
    {0, 0, -20, 0, 0},
    {0, 0, -30, 0, 0},
    {0, -2, -10, 0, 0},
    {0, 0, -10, 0, 0},
    {0, 0, -10, 0, 0},
};

/* $1F104: players 1..num_players */
uint32_t landing_site_taken(int16_t site)
{
    for (int16_t player = 1; player <= num_players; player++)
        if (player_landing_site[player] == site)
            return 1;
    return 0;
}

/* $1F136: 1 if a site in this site's conflict mask is already taken */
uint32_t nearby_site_taken(int16_t site)
{
    uint16_t conflicts = site_conflicts[site], bit = 1;
    for (int16_t other = 0; other < LANDING_SITES; other++, bit = (uint16_t)(bit << 1))
        if ((conflicts & bit) && (uint16_t)landing_site_taken(other))
            return 1;
    return 0;
}

/* $1F17A: the astronef faces 1, or 0 when the unit on the hex in direction 0 is a turret (no on-board test,
 * no ore test: an ore number reads a record past the table, as the original's) */
void orient_astronef(uint8_t *astronef)
{
    int16_t col = (int8_t)astronef[UNIT_COL], row = (int8_t)astronef[UNIT_ROW];
    hex_neighbour(&col, &row, 0);
    int16_t occupant = unit_map[board_index(col, row)];
    astronef[UNIT_FACING] = ASTRONEF_FACING;
    if (occupant && unit_record_at(occupant)[UNIT_TYPE] == TURRET)
        astronef[UNIT_FACING] = 0;
}

/* $20D60: while two action points remain, each of the player's turrets awaiting rebuilding (FLAG_REBUILDABLE) on a
 * hex outside the other players' zones is free again for TURRET_REBUILD_COST points; the view then centres on
 * the last one rebuilt and the board is redrawn */
void ai_rebuild_turrets(void)
{
    int16_t player = current_player, col = -1, row = 0;
    uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT && action_points >= TURRET_REBUILD_COST; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (unit[UNIT_OWNER] != (uint16_t)player || unit[UNIT_TYPE] != TURRET || !(unit[UNIT_FLAGS] & FLAG_REBUILDABLE))
            continue;
        if (!(int16_t)hex_flags_clear((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW], other_players_bits[player]))
            continue;
        unit[UNIT_FLAGS] = FLAG_FREE;
        action_points = (int16_t)(action_points - TURRET_REBUILD_COST);
        col = (int8_t)unit[UNIT_COL];
        row = (int8_t)unit[UNIT_ROW];
    }
    if (col >= 0) {
        center_view_on(col, row);
        redraw_board();
    }
}

/* computer_deploy's busy-waits on sample_playing after its last two sounds: the original's re-reads of it */
#define DEPLOY_SAMPLE_WAIT_PC   0x1f654u
#define DEPLOY_SOUND_WAIT_PC    0x1f662u

/* a deployment record's words, as computer_deploy reads them (each a big-endian word of the .dep file) */
enum deploy_word { DEPLOY_TYPE, DEPLOY_COL, DEPLOY_ROW, DEPLOY_COL2, DEPLOY_ROW2, DEPLOY_FLAGS, DEPLOY_WORDS };

/* the deployed units off the unit map (0), or back on it, around computer_deploy's animation */
static void map_placed(const int16_t *placed, int put_back)
{
    for (int16_t n = 0; n < DEPLOY_ANIMATED_UNITS; n++) {
        const uint8_t *unit = unit_record_at(placed[n]);
        unit_map[board_index((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW])] = put_back ? (uint8_t)placed[n] : 0;
    }
}

/* $1F1F6: `player`'s units deployed from deploiNN.dep (NN = `site`): each record (type, col, row, col2, row2, flags
 * words; type -1 ends) places a unit -- a turret (the slot's next), the astronef, or else (only when not
 * `animate`) the list's first unit of the type, taken out of it -- on the unit map (a pontoon on its map, a barge
 * on both its hexes), or aboard the unit at (col, row) when flags has DEPLOY_ABOARD; then its flags, hexes and
 * facing (a barge's towards its second hex, any other gone). Then the astronef oriented, the view centred on it, and
 * the hold's count redone. When `animate`, the four placed units (the astronef and its turrets) are lifted, the view
 * scrolled there and the landing animated (deploy_path_xs / _ys) -- either cut short returns -1 -- then put back,
 * with the landing sounds waited out. 0 when done. */
int32_t computer_deploy(int16_t player, int16_t site, int16_t animate)
{
    deploy_file_name[DEPLOY_NAME_TENS] = (char)(site / 10 + '0');
    deploy_file_name[DEPLOY_NAME_TENS + 1] = (char)(site % 10 + '0');
    int16_t record[DEPLOY_WORDS];
    int16_t placed[DEPLOY_PLACED_MAX], placed_count = 0, turret = 0;   /* placed: uncleared, as the original's frame */
    uint8_t *list = player_unit_lists[player];
    int16_t handle = (int16_t)gemdos_fopen(LEGACY_IMAGE, LEGACY_ADDRESS(deploy_file_name), 0);
    for (;;) {
        gemdos_fread(LEGACY_IMAGE, handle, LEGACY_ADDRESS(&record[DEPLOY_TYPE]), 2);
        int16_t type = record[DEPLOY_TYPE];
        if (type == DEPLOY_END)
            break;
        for (int word = DEPLOY_COL; word < DEPLOY_WORDS; word++)
            gemdos_fread(LEGACY_IMAGE, handle, LEGACY_ADDRESS(&record[word]), 2);
        int16_t col = record[DEPLOY_COL], row = record[DEPLOY_ROW], col2 = record[DEPLOY_COL2], row2 = record[DEPLOY_ROW2];
        uint8_t flags = (uint8_t)record[DEPLOY_FLAGS];
        int16_t unit_no;
        if (type == TURRET) {
            unit_no = player_turrets[player][turret];
            turret++;
        } else if (type == ASTRONEF) {
            unit_no = player_astronef[player];
        } else if (animate) {
            continue;
        } else {
            unit_no = first_unit_of_type_in_list(LEGACY_IMAGE, type, LEGACY_ADDRESS(list));
            remove_from_unit_list(LEGACY_IMAGE, (uint16_t)unit_no, LEGACY_ADDRESS(list));
        }
        uint8_t *unit = unit_record_at(unit_no);
        if (flags & DEPLOY_ABOARD) {
            uint8_t carrier_no = unit_map[board_index(col, row)];
            unit[UNIT_TRANSPORTER] = 0;                /* the original's move.w of the carrier's number */
            unit[UNIT_TRANSPORTER + 1] = carrier_no;
            uint8_t *carrier = unit_record_at(carrier_no);
            carrier[UNIT_CARGO + first_free_cargo_slot(carrier)] = (uint8_t)unit_no;
        } else {
            (type == PONTOON ? pontoon_map : unit_map)[board_index(col, row)] = (uint8_t)unit_no;
            if (type == BARGE)
                unit_map[board_index(col2, row2)] = (uint8_t)unit_no;
        }
        if (animate)
            placed[placed_count++] = unit_no;
        unit[UNIT_FLAGS] = flags;
        unit[UNIT_COL] = (uint8_t)col;
        unit[UNIT_ROW] = (uint8_t)row;
        unit[UNIT_COL2] = (uint8_t)col2;
        unit[UNIT_ROW2] = (uint8_t)row2;
        if (unit[UNIT_TYPE] != BARGE)
            unit[UNIT_FACING] = FACING_GONE;
        else if (!(unit[UNIT_FLAGS] & DEPLOY_ABOARD))
            unit[UNIT_FACING] = (uint8_t)hex_direction_to((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW], (int8_t)unit[UNIT_COL2],
                                                          (int8_t)unit[UNIT_ROW2]);
    }
    gemdos_fclose(LEGACY_IMAGE, handle);
    uint8_t *astronef = unit_record_at(player_astronef[player]);
    orient_astronef(astronef);
    center_view_on((int8_t)astronef[UNIT_COL], (int8_t)astronef[UNIT_ROW]);
    uint8_t slot = astronef[UNIT_SLOT];
    player_hold_counts[slot] = count_unit_list(player_unit_lists[slot]);
    if (!animate)
        return 0;
    map_placed(placed, 0);
    const uint8_t *last = unit_record_at(placed[DEPLOY_ANIMATED_UNITS - 1]);
    center_view_on((int8_t)last[UNIT_COL], (int8_t)last[UNIT_ROW]);
    sfx_12();
    if (scroll_view_to(0, 0, view_col, view_row))
        return -1;
    if (animate_path(0, DEPLOY_PATH_Y, player_astronef[player], last[UNIT_FACING], deploy_path_xs, deploy_path_ys, 1))
        return -1;
    map_placed(placed, 1);
    redraw_board();
    stop_looping_sample();
    sfx_12_short();
    if (!sample_waited_out(DEPLOY_SAMPLE_WAIT_PC))
        return 0;
    sfx_04();
    sample_waited_out(DEPLOY_SOUND_WAIT_PC);
    return 0;
}

/* $1F096: a computer player's landing site: xbios_random mod 15 until a site 1..14 that neither another player
 * took (landing_site_taken) nor lies next to one taken (nearby_site_taken); then its deployment, animated
 * (computer_deploy). The site, or -1 when the animation was cut short (the looping sound stopped, the input
 * waited out). */
int16_t computer_choose_landing(void)
{
    int16_t site;
    do
        site = (int16_t)lmod_signed((uint32_t)xbios_random(LEGACY_IMAGE), LANDING_SITES);
    while (!site || site >= LANDING_SITES || (uint16_t)landing_site_taken(site) || (uint16_t)nearby_site_taken(site));
    if ((int16_t)computer_deploy(current_player, site, 1) >= 0)
        return site;
    stop_looping_sample();
    wait_input_released();
    return -1;
}

/* A turn's action points, the same in computer_turn ($1ED18) and human_turn ($108EA): the base, what the player
 * banked last turn and POINTS_PER_ASTRONEF per astronef owned past the first */
void start_turn_points(int16_t base_points)
{
    int16_t points = (int16_t)((player_astronefs_owned[current_player] - 1) * POINTS_PER_ASTRONEF);
    action_points = (int16_t)(points + saved_action_points[current_player] + base_points);
}

/* The turn's end in both: what is left banked in steps of BANKED_POINTS_STEP, at most BANKED_POINTS_MAX (the
 * slot written, then read back) */
void bank_turn_points(void)
{
    int16_t points = action_points;
    saved_action_points[current_player] = (int16_t)(points - points % BANKED_POINTS_STEP);
    if (saved_action_points[current_player] > BANKED_POINTS_MAX)
        saved_action_points[current_player] = BANKED_POINTS_MAX;
}

/* $1EE7E-$1EF48 (in computer_turn): the captures and shots, best plan first, while any can be planned -- an enemy
 * astronef with no turret left before all, the turrets rebuilt after it; then the points the plans counted as spent
 * (their mountain bonus) given back, and a mountain tank split for each while points last */
static void ai_fight(void)
{
    uint8_t astronef_plan[AI_ASTRONEF_PLAN_BYTES];
    for (;;) {
        capture_plan[PLAN_SCORE_WORD] = 0;
        shot_plan[PLAN_SCORE_WORD] = 0;
        computer_view_update();
        if (ai_plan_astronef_capture(LEGACY_IMAGE, LEGACY_ADDRESS(astronef_plan))) {
            ai_exec_astronef_capture(LEGACY_IMAGE, LEGACY_ADDRESS(astronef_plan));
            ai_rebuild_turrets();
            continue;
        }
        computer_view_update();
        ai_rebuild_turrets();
        computer_view_update();
        int16_t captured = ai_try_capture(LEGACY_IMAGE);
        int16_t attacked = ai_try_attack(LEGACY_IMAGE);
        if (!attacked) {
            if (!captured)
                break;
            ai_exec_capture(LEGACY_IMAGE, LEGACY_ADDRESS(capture_plan));
        } else if (captured && capture_plan[PLAN_SCORE_WORD] >= shot_plan[PLAN_SCORE_WORD]) {
            ai_exec_capture(LEGACY_IMAGE, LEGACY_ADDRESS(capture_plan));
        } else {
            ai_exec_fire(LEGACY_IMAGE, LEGACY_ADDRESS(shot_plan));
        }
    }
    computer_view_update();
    action_points = (int16_t)(action_points + action_points_spent);
    for (;;) {                                    /* spent-- != 0 && points > 0: the count is left one below zero */
        int16_t spent = action_points_spent;
        action_points_spent = (int16_t)(spent - 1);
        if (!spent || action_points <= 0)
            break;
        ai_split_mountain_tanks(LEGACY_IMAGE);
    }
    action_points_spent = 0;
    computer_view_update();
}

/* $1EF8A-$1F024 (in computer_turn), before AI_RETURN_TURN: a weather layer fetches ore to build a crab (none, or fewer
 * than AI_CRABS_WANTED) or a tank (fewer than AI_TANKS_PER_ASTRONEF per astronef) the reserve still holds, the
 * astronefs load the ore beside them, and the carriers haul ore (ai_ore_haul_step, AI_HAUL_TRIES at most) */
static void ai_gather(void)
{
    if (!ai_crabs && reserve_has_crab)
        ai_layer_fetch_and_build(LEGACY_IMAGE, CRAB);
    else if (ai_tanks < (int16_t)(ai_astronefs * AI_TANKS_PER_ASTRONEF) && reserve_has_tank)
        ai_layer_fetch_and_build(LEGACY_IMAGE, TANK);
    else if (ai_crabs < AI_CRABS_WANTED && reserve_has_crab)
        ai_layer_fetch_and_build(LEGACY_IMAGE, CRAB);
    computer_view_update();
    while (action_points > 0 && ai_astronefs_load_ore(LEGACY_IMAGE))
        ;
    ai_haul_stop = 0;
    for (int16_t tries = 0; !ai_haul_stop && action_points > 0 && tries < AI_HAUL_TRIES; tries++) {
        ai_ore_haul_step(LEGACY_IMAGE);
        computer_view_update();
    }
}

/* the points kept back from the gathering: BANKED_POINTS_MAX above it, BANKED_POINTS_STEP above that, else none */
static int16_t points_kept_back(int16_t points_left)
{
    return points_left > BANKED_POINTS_MAX ? BANKED_POINTS_MAX : points_left > BANKED_POINTS_STEP ? BANKED_POINTS_STEP : 0;
}

/* $1ECF4: the computer's turn, `kind` (player_is_computer) picking its unit-value tables. Action points as for a human
 * (base + banked + POINTS_PER_ASTRONEF per astronef owned past the first); each alliance with an active human breaks
 * one time in eight. Kind AI_KIND_SINKER may sink a human's unit; the stranded units are freed. On the last turn the
 * take-off cost is set aside while the units close in on the astronefs, which then take off. Otherwise the mountain
 * tanks are split, the fight runs (ai_fight), up to 10 points are kept back (bonus_action_points: 10 above 10, 5
 * above 5), and the units close in on the astronefs from AI_RETURN_TURN, or gather ore before it (ai_gather); the
 * points kept back are returned. What is left is banked in steps of 5, at most 10. */
void computer_turn(int16_t base_points, int16_t kind)
{
    set_mouse_hidden(1);
    xbios_vsync(LEGACY_IMAGE);
    skip_requested = 0;
    update_unit_stuck_flags(LEGACY_IMAGE, current_player);
    start_turn_points(base_points);
    blink_phase = 0;
    for (int16_t other = 1; other < num_players; other++) {
        if (!player_active[other] || player_is_computer[other] || (xbios_random(LEGACY_IMAGE) & ALLIANCE_BREAK_MASK))
            continue;
        int16_t player = current_player;
        alliance_matrix[other][player] = 0;
        alliance_matrix[player][other] = 0;
    }
    ai_unit_values = ai_kind_unit_values[kind];
    ai_type_values = ai_kind_type_values[kind];
    action_points_spent = 0;
    redraw_board();
    ai_haul_stop = 0;
    ai_list_changed = 0;
    carve_graph_slots(ai_graph_neighbours_2, pak_screen_buffer);
    computer_view_update();
    if (kind == AI_KIND_SINKER)
        ai_kind5_sink_human_unit(LEGACY_IMAGE);
    ai_free_stranded(LEGACY_IMAGE);
    if (turn_number == LAST_TURN) {
        ai_take_off_cost(LEGACY_IMAGE);
        action_points = (int16_t)(action_points - action_points_spent);
        ai_return_to_astronefs(LEGACY_IMAGE, 0);
        computer_view_shown = 0;
        action_points = (int16_t)(action_points + action_points_spent);
        computer_take_off(LEGACY_IMAGE);
    } else {
        if (check_mountain_tanks(LEGACY_IMAGE, current_player, 0))
            ai_split_mountain_tanks(LEGACY_IMAGE);
        ai_fight();
        bonus_action_points = points_kept_back(action_points);
        if (turn_number < AI_RETURN_TURN) {
            count_reserve_units();
            ai_count_units_by_type(LEGACY_IMAGE, current_player);
            action_points = (int16_t)(action_points - bonus_action_points);
            ai_list_changed = 0;
            ai_gather();
        } else {
            action_points = (int16_t)(action_points - bonus_action_points);
            ai_return_to_astronefs(LEGACY_IMAGE, 1);
        }
        action_points = (int16_t)(action_points + bonus_action_points);
    }
    bank_turn_points();
}
