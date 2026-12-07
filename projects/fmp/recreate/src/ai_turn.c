/* ai_turn module helpers, verified against the original by test/test_catalog.py (gen_cargo.py). */
#include "machine.h"
#include "cargo.h"
#include "hex.h"
#include "players.h"
#include "panels.h"
#include "ai_script.h"
#include "arith.h"
#include "misc.h"
#include "frame.h"
#include "sound.h"
#include "tos.h"
#include "units.h"
#include "cursor.h"
#include "scores.h"
#include "menu.h"

/* $1F104: players 1..num_players */
uint32_t landing_site_taken(uint8_t *image, int16_t site)
{
    int16_t players = (int16_t)be16(image + NUM_PLAYERS);
    for (int16_t player = 1; player <= players; player++)
        if ((int16_t)be16(image + PLAYER_LANDING_SITE + 2u * (uint32_t)player) == site)
            return 1;
    return 0;
}

/* $1F136: 1 if a site in this site's conflict mask is already taken */
uint32_t nearby_site_taken(uint8_t *image, int16_t site)
{
    uint16_t conflicts = be16(image + (SITE_CONFLICTS + (uint32_t)((int32_t)site * 2)));
    uint16_t bit = 1;
    for (int16_t other = 0; other < LANDING_SITES; other++, bit = (uint16_t)(bit << 1))
        if ((conflicts & bit) && (uint16_t)landing_site_taken(image, other))
            return 1;
    return 0;
}

/* $1F17A: the astronef faces 1, or 0 when the unit on the hex in direction 0 is a turret (no on-board test,
 * no ore test: an ore number reads a record past the table, as the original's) */
void orient_astronef(uint8_t *image, uint32_t astronef)
{
    int16_t col = (int8_t)image[astronef + UNIT_COL], row = (int8_t)image[astronef + UNIT_ROW];
    hex_neighbour(image, &col, &row, 0);
    int16_t occupant = image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)];
    image[astronef + UNIT_FACING] = ASTRONEF_FACING;
    if (occupant && image[unit_record(image, occupant) + UNIT_TYPE] == TURRET)
        image[astronef + UNIT_FACING] = 0;
}

/* $20D60: while two action points remain, each of the player's turrets awaiting rebuilding (FLAG_REBUILDABLE) on a
 * hex outside the other players' zones is free again for TURRET_REBUILD_COST points; the view then centres on
 * the last one rebuilt and the board is redrawn */
void ai_rebuild_turrets(uint8_t *image)
{
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER), col = -1, row = 0;
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < UNIT_COUNT && (int16_t)be16(image + ACTION_POINTS) >= TURRET_REBUILD_COST;
         n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (image[unit + UNIT_OWNER] != (uint16_t)player || image[unit + UNIT_TYPE] != TURRET || !(image[unit + UNIT_FLAGS] & FLAG_REBUILDABLE))
            continue;
        int16_t others = (int16_t)be16(image + (OTHER_PLAYERS_BITS + (uint32_t)((int32_t)player * 2)));
        if (!(int16_t)hex_flags_clear(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW], others))
            continue;
        image[unit + UNIT_FLAGS] = FLAG_FREE;
        wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - TURRET_REBUILD_COST));
        col = (int8_t)image[unit + UNIT_COL], row = (int8_t)image[unit + UNIT_ROW];
    }
    if (col >= 0) {
        center_view_on(image, col, row);
        redraw_board(image);
    }
}

/* computer_deploy's busy-waits on SAMPLE_PLAYING after its last two sounds: the original's re-reads of it */
#define DEPLOY_SAMPLE_WAIT_PC   0x1f654u
#define DEPLOY_SOUND_WAIT_PC    0x1f662u

/* a deployment record's words, as computer_deploy reads them (each a big-endian word of the .dep file) */
enum deploy_word { DEPLOY_TYPE, DEPLOY_COL, DEPLOY_ROW, DEPLOY_COL2, DEPLOY_ROW2, DEPLOY_FLAGS, DEPLOY_WORDS };

static uint8_t *map_cell(uint8_t *image, uint32_t map_ptr, int16_t col, int16_t row)
{
    return image + be32(image + map_ptr) + (uint32_t)((int32_t)col * BOARD_ROWS + row);
}

/* the deployed units off the unit map (0), or back on it, around computer_deploy's animation */
static void map_placed(uint8_t *image, const int16_t *placed, int put_back)
{
    for (int16_t n = 0; n < DEPLOY_ANIMATED_UNITS; n++) {
        uint32_t unit = unit_record(image, placed[n]);
        *map_cell(image, UNIT_MAP_PTR, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW]) = put_back ? (uint8_t)placed[n] : 0;
    }
}

/* $1F1F6: `player`'s units deployed from deploiNN.dep (NN = `site`): each record (type, col, row, col2, row2, flags
 * words; type -1 ends) places a unit -- a turret (the slot's next), the astronef, or else (only when not
 * `animate`) the list's first unit of the type, taken out of it -- on the unit map (a pontoon on its map, a barge
 * on both its hexes), or aboard the unit at (col, row) when flags has DEPLOY_ABOARD; then its flags, hexes and
 * facing (a barge's towards its second hex, any other gone). Then the astronef oriented, the view centred on it, and
 * the hold's count redone. When `animate`, the four placed units (the astronef and its turrets) are lifted, the view
 * scrolled there and the landing animated (DEPLOY_PATH_XS / _YS) -- either cut short returns -1 -- then put back,
 * with the landing sounds waited out. 0 when done. */
int32_t computer_deploy(uint8_t *image, int16_t player, int16_t site, int16_t animate)
{
    image[DEPLOY_NAME + DEPLOY_NAME_TENS] = (uint8_t)(site / 10 + '0');
    image[DEPLOY_NAME + DEPLOY_NAME_TENS + 1] = (uint8_t)(site % 10 + '0');
    FRAME_ARRAY(record, DEPLOY_WORDS * 2);
    int16_t placed[DEPLOY_PLACED_MAX], placed_count = 0, turret = 0;   /* placed: uncleared, as the original's frame */
    uint32_t list = be32(image + (PLAYER_UNIT_LISTS + (uint32_t)((int32_t)player * 4)));
    int16_t handle = (int16_t)gemdos_fopen(image, DEPLOY_NAME, 0);
    for (;;) {
        gemdos_fread(image, handle, record + 2 * DEPLOY_TYPE, 2);
        int16_t type = (int16_t)be16(image + record + 2 * DEPLOY_TYPE);
        if (type == DEPLOY_END)
            break;
        for (uint32_t word = DEPLOY_COL; word < DEPLOY_WORDS; word++)
            gemdos_fread(image, handle, record + 2 * word, 2);
        int16_t col = (int16_t)be16(image + record + 2 * DEPLOY_COL), row = (int16_t)be16(image + record + 2 * DEPLOY_ROW);
        int16_t col2 = (int16_t)be16(image + record + 2 * DEPLOY_COL2), row2 = (int16_t)be16(image + record + 2 * DEPLOY_ROW2);
        uint8_t flags = image[record + 2 * DEPLOY_FLAGS + 1];
        int16_t unit_no;
        if (type == TURRET) {
            unit_no = (int16_t)be16(image + (PLAYER_TURRETS + (uint32_t)((int32_t)player * TURRETS_PER_ASTRONEF * 2 + turret * 2)));
            turret++;
        } else if (type == ASTRONEF) {
            unit_no = (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)player * 2)));
        } else if (animate) {
            continue;
        } else {
            unit_no = first_unit_of_type_in_list(image, type, list);
            remove_from_unit_list(image, (uint16_t)unit_no, list);
        }
        uint32_t unit = unit_record(image, unit_no);
        if (flags & DEPLOY_ABOARD) {
            uint16_t carrier_no = *map_cell(image, UNIT_MAP_PTR, col, row);
            wr16(image + unit + UNIT_TRANSPORTER, carrier_no);
            uint32_t carrier = unit_record(image, (int16_t)carrier_no);
            image[carrier + UNIT_CARGO + (uint32_t)(int32_t)first_free_cargo_slot(image + carrier)] = (uint8_t)unit_no;
        } else {
            *map_cell(image, type == PONTOON ? PONTOON_MAP_PTR : UNIT_MAP_PTR, col, row) = (uint8_t)unit_no;
            if (type == BARGE)
                *map_cell(image, UNIT_MAP_PTR, col2, row2) = (uint8_t)unit_no;
        }
        if (animate)
            placed[placed_count++] = unit_no;
        image[unit + UNIT_FLAGS] = flags;
        image[unit + UNIT_COL] = (uint8_t)col;
        image[unit + UNIT_ROW] = (uint8_t)row;
        image[unit + UNIT_COL2] = (uint8_t)col2;
        image[unit + UNIT_ROW2] = (uint8_t)row2;
        if (image[unit + UNIT_TYPE] != BARGE)
            image[unit + UNIT_FACING] = FACING_GONE;
        else if (!(image[unit + UNIT_FLAGS] & DEPLOY_ABOARD))
            image[unit + UNIT_FACING] = (uint8_t)hex_direction_to(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW],
                                                                  (int8_t)image[unit + UNIT_COL2], (int8_t)image[unit + UNIT_ROW2]);
    }
    gemdos_fclose(image, handle);
    uint32_t astronef = unit_record(image, (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)player * 2))));
    orient_astronef(image, astronef);
    center_view_on(image, (int8_t)image[astronef + UNIT_COL], (int8_t)image[astronef + UNIT_ROW]);
    uint8_t slot = image[astronef + UNIT_SLOT];
    wr16(image + (PLAYER_HOLD_COUNTS + 2u * slot), (uint16_t)count_unit_list(image + be32(image + (PLAYER_UNIT_LISTS + 4u * slot))));
    if (!animate)
        return 0;
    map_placed(image, placed, 0);
    uint32_t last = unit_record(image, placed[DEPLOY_ANIMATED_UNITS - 1]);
    center_view_on(image, (int8_t)image[last + UNIT_COL], (int8_t)image[last + UNIT_ROW]);
    sfx_12(image);
    if (scroll_view_to(image, 0, 0, (int16_t)be16(image + VIEW_COL), (int16_t)be16(image + VIEW_ROW)))
        return -1;
    if (animate_path(image, 0, DEPLOY_PATH_Y, (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)player * 2))),
                     image[last + UNIT_FACING], DEPLOY_PATH_XS, DEPLOY_PATH_YS, 1))
        return -1;
    map_placed(image, placed, 1);
    redraw_board(image);
    stop_looping_sample(image);
    sfx_12_short(image);
    if (!sample_waited_out(image, DEPLOY_SAMPLE_WAIT_PC))
        return 0;
    sfx_04(image);
    sample_waited_out(image, DEPLOY_SOUND_WAIT_PC);
    return 0;
}

/* $1F096: a computer player's landing site: xbios_random mod 15 until a site 1..14 that neither another player
 * took (landing_site_taken) nor lies next to one taken (nearby_site_taken); then its deployment, animated
 * (computer_deploy). The site, or -1 when the animation was cut short (the looping sound stopped, the input
 * waited out). */
int16_t computer_choose_landing(uint8_t *image)
{
    int16_t site;
    do
        site = (int16_t)lmod_signed(image, (uint32_t)xbios_random(image), LANDING_SITES);
    while (!site || site >= LANDING_SITES || (uint16_t)landing_site_taken(image, site) || (uint16_t)nearby_site_taken(image, site));
    if ((int16_t)computer_deploy(image, (int16_t)be16(image + CURRENT_PLAYER), site, 1) >= 0)
        return site;
    stop_looping_sample(image);
    wait_input_released(image);
    return -1;
}

/* computer_turn's helpers (inline in $1ECF4): a global word, signed */
static int16_t word_of(const uint8_t *image, uint32_t at)
{
    return (int16_t)be16(image + at);
}

/* ACTION_POINTS += delta (the turn's add.w / sub.w on it) */
static void add_points(uint8_t *image, int16_t delta)
{
    wr16(image + ACTION_POINTS, (uint16_t)(word_of(image, ACTION_POINTS) + delta));
}

/* the current player's word in a per-player table */
static uint32_t current_slot(const uint8_t *image, uint32_t table)
{
    return table + 2u * (uint32_t)(int32_t)word_of(image, CURRENT_PLAYER);
}

/* A turn's action points, the same in computer_turn ($1ED18) and human_turn ($108EA): the base, what the player
 * banked last turn and POINTS_PER_ASTRONEF per astronef owned past the first */
void start_turn_points(uint8_t *image, int16_t base_points)
{
    int16_t points = (int16_t)((word_of(image, current_slot(image, ASTRONEFS_OWNED)) - 1) * POINTS_PER_ASTRONEF);
    points = (int16_t)(points + word_of(image, current_slot(image, SAVED_ACTION_POINTS)) + base_points);
    wr16(image + ACTION_POINTS, (uint16_t)points);
}

/* The turn's end in both: what is left banked in steps of BANKED_POINTS_STEP, at most BANKED_POINTS_MAX (the
 * slot written, then read back) */
void bank_turn_points(uint8_t *image)
{
    uint32_t banked = current_slot(image, SAVED_ACTION_POINTS);
    int16_t points = word_of(image, ACTION_POINTS);
    wr16(image + banked, (uint16_t)(points - points % BANKED_POINTS_STEP));
    if (word_of(image, current_slot(image, SAVED_ACTION_POINTS)) > BANKED_POINTS_MAX)
        wr16(image + current_slot(image, SAVED_ACTION_POINTS), BANKED_POINTS_MAX);
}

/* $1EE7E-$1EF48 (in computer_turn): the captures and shots, best plan first, while any can be planned -- an enemy
 * astronef with no turret left before all, the turrets rebuilt after it; then the points the plans counted as spent
 * (their mountain bonus) given back, and a mountain tank split for each while points last */
static void ai_fight(uint8_t *image)
{
    FRAME_ARRAY(astronef_plan, AI_ASTRONEF_PLAN_BYTES);
    for (;;) {
        wr16(image + CAPTURE_PLAN + PLAN_SCORE, 0);
        wr16(image + SHOT_PLAN + PLAN_SCORE, 0);
        computer_view_update(image);
        if (ai_plan_astronef_capture(image, astronef_plan)) {
            ai_exec_astronef_capture(image, astronef_plan);
            ai_rebuild_turrets(image);
            continue;
        }
        computer_view_update(image);
        ai_rebuild_turrets(image);
        computer_view_update(image);
        int16_t captured = ai_try_capture(image);
        int16_t attacked = ai_try_attack(image);
        if (!attacked) {
            if (!captured)
                break;
            ai_exec_capture(image, CAPTURE_PLAN);
        } else if (captured && word_of(image, CAPTURE_PLAN + PLAN_SCORE) >= word_of(image, SHOT_PLAN + PLAN_SCORE)) {
            ai_exec_capture(image, CAPTURE_PLAN);
        } else {
            ai_exec_fire(image, SHOT_PLAN);
        }
    }
    computer_view_update(image);
    add_points(image, word_of(image, ACTION_POINTS_SPENT));
    for (;;) {                                    /* spent-- != 0 && points > 0: the count is left one below zero */
        int16_t spent = word_of(image, ACTION_POINTS_SPENT);
        wr16(image + ACTION_POINTS_SPENT, (uint16_t)(spent - 1));
        if (!spent || word_of(image, ACTION_POINTS) <= 0)
            break;
        ai_split_mountain_tanks(image);
    }
    wr16(image + ACTION_POINTS_SPENT, 0);
    computer_view_update(image);
}

/* $1EF8A-$1F024 (in computer_turn), before AI_RETURN_TURN: a weather layer fetches ore to build a crab (none, or fewer than AI_CRABS_WANTED) or a tank
 * (fewer than AI_TANKS_PER_ASTRONEF per astronef) the reserve still holds, the astronefs load the ore beside them,
 * and the carriers haul ore (ai_ore_haul_step, AI_HAUL_TRIES at most) */
static void ai_gather(uint8_t *image)
{
    if (!word_of(image, AI_CRABS) && word_of(image, RESERVE_HAS_CRAB))
        ai_layer_fetch_and_build(image, CRAB);
    else if (word_of(image, AI_TANKS) < (int16_t)(word_of(image, AI_ASTRONEFS) * AI_TANKS_PER_ASTRONEF) && word_of(image, RESERVE_HAS_TANK))
        ai_layer_fetch_and_build(image, TANK);
    else if (word_of(image, AI_CRABS) < AI_CRABS_WANTED && word_of(image, RESERVE_HAS_CRAB))
        ai_layer_fetch_and_build(image, CRAB);
    computer_view_update(image);
    while (word_of(image, ACTION_POINTS) > 0 && ai_astronefs_load_ore(image))
        ;
    wr16(image + AI_HAUL_STOP, 0);
    for (int16_t tries = 0; !word_of(image, AI_HAUL_STOP) && word_of(image, ACTION_POINTS) > 0 && tries < AI_HAUL_TRIES; tries++) {
        ai_ore_haul_step(image);
        computer_view_update(image);
    }
}

/* $1ECF4: the computer's turn, `kind` (PLAYER_KIND) picking its unit-value tables. Action points as for a human
 * (base + banked + POINTS_PER_ASTRONEF per astronef owned past the first); each alliance with an active human breaks
 * one time in eight. Kind AI_KIND_SINKER may sink a human's unit; the stranded units are freed. On the last turn the
 * take-off cost is set aside while the units close in on the astronefs, which then take off. Otherwise the mountain
 * tanks are split, the fight runs (ai_fight), up to 10 points are kept back (BONUS_ACTION_POINTS: 10 above 10, 5
 * above 5), and the units close in on the astronefs from AI_RETURN_TURN, or gather ore before it (ai_gather); the
 * points kept back are returned. What is left is banked in steps of 5, at most 10. */
void computer_turn(uint8_t *image, int16_t base_points, int16_t kind)
{
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    wr16(image + SKIP_REQUESTED, 0);
    update_unit_stuck_flags(image, word_of(image, CURRENT_PLAYER));
    start_turn_points(image, base_points);
    wr16(image + BLINK_PHASE, 0);
    for (int16_t other = 1; other < word_of(image, NUM_PLAYERS); other++) {
        if (!word_of(image, PLAYER_ACTIVE + 2u * (uint32_t)other) || word_of(image, PLAYER_KIND + 2u * (uint32_t)other)
            || (xbios_random(image) & ALLIANCE_BREAK_MASK))
            continue;
        int16_t player = word_of(image, CURRENT_PLAYER);
        wr16(image + (ALLIANCE_MATRIX + (uint32_t)((int32_t)other * 16 + (int32_t)player * 2)), 0);
        wr16(image + (ALLIANCE_MATRIX + (uint32_t)((int32_t)player * 16 + (int32_t)other * 2)), 0);
    }
    wr32(image + AI_UNIT_VALUES_PTR, AI_KIND_UNIT_VALUES + (uint32_t)((int32_t)kind * AI_KIND_UNIT_VALUES_BYTES));
    wr32(image + AI_TYPE_VALUES_PTR, AI_KIND_TYPE_VALUES + (uint32_t)((int32_t)kind * AI_KIND_TYPE_VALUES_BYTES));
    wr16(image + ACTION_POINTS_SPENT, 0);
    redraw_board(image);
    wr16(image + AI_HAUL_STOP, 0);
    wr16(image + AI_LIST_CHANGED, 0);
    carve_graph_slots(image, AI_GRAPH_NEIGHBOURS_2, be32(image + PAK_SCREEN_BUFFER));
    computer_view_update(image);
    if (kind == AI_KIND_SINKER)
        ai_kind5_sink_human_unit(image);
    ai_free_stranded(image);
    if (word_of(image, TURN_NUMBER) == LAST_TURN) {
        ai_take_off_cost(image);
        add_points(image, (int16_t)-word_of(image, ACTION_POINTS_SPENT));
        ai_return_to_astronefs(image, 0);
        wr16(image + COMPUTER_VIEW_SHOWN, 0);
        add_points(image, word_of(image, ACTION_POINTS_SPENT));
        computer_take_off(image);
    } else {
        if (check_mountain_tanks(image, word_of(image, CURRENT_PLAYER), 0))
            ai_split_mountain_tanks(image);
        ai_fight(image);
        int16_t points_left = word_of(image, ACTION_POINTS);
        wr16(image + BONUS_ACTION_POINTS, points_left > BANKED_POINTS_MAX ? BANKED_POINTS_MAX
                                          : points_left > BANKED_POINTS_STEP ? BANKED_POINTS_STEP : 0);
        if (word_of(image, TURN_NUMBER) < AI_RETURN_TURN) {
            count_reserve_units(image);
            ai_count_units_by_type(image, word_of(image, CURRENT_PLAYER));
            add_points(image, (int16_t)-word_of(image, BONUS_ACTION_POINTS));
            wr16(image + AI_LIST_CHANGED, 0);
            ai_gather(image);
        } else {
            add_points(image, (int16_t)-word_of(image, BONUS_ACTION_POINTS));
            ai_return_to_astronefs(image, 1);
        }
        add_points(image, word_of(image, BONUS_ACTION_POINTS));
    }
    bank_turn_points(image);
}
