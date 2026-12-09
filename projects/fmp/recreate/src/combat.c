/* The fire and capture rules, native (batch 150): their facing table pinned in combat.c, the shot's state and the
 * turn's action points in world_state.c. Verified on target by atari/splice/test_splice.py (gen_players.py, gen_batch6,
 * 92, 118 and the turn batches). */
#include "machine.h"
#include "players.h"
#include "hex.h"
#include "cargo.h"
#include "units.h"
#include "tos.h"
#include "screen.h"
#include "text.h"
#include "cursor.h"
#include "ikbd.h"
#include "gfx.h"
#include "misc.h"
#include "sound.h"
#include "scores.h"
#include "sched.h"
#include "fmp_at.h"

/* per ring entry (ring_col_deltas, ring_row_deltas_*), the facing it lies in: the original's bytes (a pad byte follows) */
FMP_AT(0x28efc) const int8_t ring_facings[RING_ENTRIES] = {
    5, 6, 6, 0, 5, 5, 6, 0, 0, 4, 5, 5, 0, 0, 1, 4, 4, 4, 6, 1, 1, 1, 4, 3, 3, 2, 2, 1, 3, 3, 7, 2, 2, 3, 7, 7, 2,
};

/* $13B06: the turrets of `player`'s astronef not destroyed (the index multiplied as a signed word, muls.w #6) */
int16_t count_turrets_left(int16_t player)
{
    int16_t left = 0;
    for (int16_t i = 0; i < TURRETS_PER_ASTRONEF; i++)
        if (!(unit_record_at(player_turrets[player][i])[UNIT_FLAGS] & FLAG_DESTROYED))
            left++;
    return left;
}

/* $13BA2: the facing of `to` seen from `from`, through the 37-entry ring table (the centre included);
 * NO_FACING when `to` is not in it */
int16_t ring_direction(int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row)
{
    const int8_t *rows = (from_col & 1) ? ring_row_deltas_odd : ring_row_deltas_even;
    for (int16_t i = 0; i < RING_ENTRIES; i++)
        if ((int16_t)(from_col + ring_col_deltas[i]) == to_col && (int16_t)(from_row + rows[i]) == to_row)
            return ring_facings[i];
    return NO_FACING;
}

/* $13F78: the unit, if it is the current player's, not stuck, a combat type (<= turret, unsigned) and
 * has at least `shots` shots left (compared unsigned); else 0. A negative unit number passes the range
 * test and indexes before the table, as in the original. */
int16_t ready_shooter(int16_t unit_no, int16_t shots)
{
    if (unit_no == 0 || unit_no >= ORE_FIRST)
        return 0;
    const uint8_t *unit = unit_record_at(unit_no);
    if (unit[UNIT_OWNER] != (uint16_t)current_player || (unit[UNIT_FLAGS] & FLAG_STUCK)
        || unit[UNIT_TYPE] > TURRET || unit[UNIT_SHOTS] < (uint16_t)shots)
        return 0;
    return unit_no;
}

/* the unit-map byte at (col, row) */
static uint8_t unit_at(int16_t col, int16_t row)
{
    return unit_map[board_index(col, row)];
}

/* $13B52: the unit_map byte under the screen point (screen_to_hex, then the hex's byte) */
uint32_t unit_at_screen(int16_t x, int16_t y, int16_t *col_out, int16_t *row_out, int16_t strip_origin)
{
    screen_to_hex(x, y, col_out, row_out, strip_origin);
    return unit_at(*col_out, *row_out);
}

/* in_shot_range (still on the image model) for the shooter's record */
static uint16_t shot_in_range(const uint8_t *shooter, int16_t col, int16_t row, int16_t target_col, int16_t target_row)
{
    return (uint16_t)in_shot_range(LEGACY_IMAGE, LEGACY_ADDRESS(shooter), col, row, target_col, target_row);
}

/* $13FD2: in_shot_range from (col, row) to the target hex -- for a barge (units 0x31..0x34), to either of
 * its two hexes instead */
uint32_t in_fire_range(const uint8_t *shooter, int16_t col, int16_t row, int16_t target_no, int16_t target_col, int16_t target_row)
{
    if (target_no >= BARGE_FIRST && target_no < BARGE_END) {
        const uint8_t *barge = unit_record_at(target_no);
        return shot_in_range(shooter, col, row, (int8_t)barge[UNIT_COL], (int8_t)barge[UNIT_ROW])
            || shot_in_range(shooter, col, row, (int8_t)barge[UNIT_COL2], (int8_t)barge[UNIT_ROW2]);
    }
    return shot_in_range(shooter, col, row, target_col, target_row) != 0;
}

/* $13E74: can the shooter fire at the target (a unit, or >= 0xf0 a hex item at (col, row))? It needs
 * `shots` shots left (unsigned); never at a destroyed turret, an astronef hull or the current player's own
 * unit; a barge is in range by either hex */
uint32_t can_fire_at(int16_t target_no, int16_t shooter_no, int16_t col, int16_t row, int16_t shots)
{
    if (unit_record_at(shooter_no)[UNIT_SHOTS] < (uint16_t)shots || target_no == 0)
        return 0;
    if (target_no >= ORE_FIRST)
        return (uint16_t)hex_in_fire_range(shooter_no, col, row) != 0;
    const uint8_t *target = unit_record_at(target_no);
    uint8_t type = target[UNIT_TYPE];
    if ((type == TURRET && (target[UNIT_FLAGS] & FLAG_DESTROYED)) || type == ASTRONEF || target[UNIT_OWNER] == (uint16_t)current_player)
        return 0;
    if (type == BARGE)
        return (uint16_t)hex_in_fire_range(shooter_no, (int8_t)target[UNIT_COL], (int8_t)target[UNIT_ROW])
            || (uint16_t)hex_in_fire_range(shooter_no, (int8_t)target[UNIT_COL2], (int8_t)target[UNIT_ROW2]);
    return (uint16_t)hex_in_fire_range(shooter_no, col, row) != 0;
}

/* $13A70: the unit number of an astronef (or one of its turrets) next to (col, row) whose turrets are all
 * destroyed, else 0. Every direction is stepped, on the board or not. */
int16_t find_capturable_astronef(int16_t col, int16_t row)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        int16_t next_col = col, next_row = row;
        hex_neighbour(&next_col, &next_row, dir);
        int16_t occupant = unit_at(next_col, next_row);
        if (occupant == 0 || occupant >= ORE_FIRST)
            continue;
        const uint8_t *unit = unit_record_at(occupant);
        if ((unit[UNIT_TYPE] == TURRET || unit[UNIT_TYPE] == ASTRONEF) && count_turrets_left(unit[UNIT_SLOT]) == 0)
            return occupant;
    }
    return 0;
}

/* the hex a shooter may step to before firing (check_fire_single / _pair): the clicked one, next to the
 * shooter, enterable (its type's barred flags, the other players' bits less the target owner's,
 * HEX_OCCUPIED), and covered by fewer than two of the target owner's units */
static int shot_step_hex(const uint8_t *shooter, int16_t target_no, int16_t x, int16_t y, int16_t skip_col, int16_t skip_row,
                         int16_t skip2_col, int16_t skip2_row, int16_t *col, int16_t *row)
{
    hex_at_screen(x, y, view_col, col, row);
    if (!(uint16_t)hexes_adjacent(*col, *row, (int8_t)shooter[UNIT_COL], (int8_t)shooter[UNIT_ROW]))
        return 0;
    int16_t barred = (int16_t)(unit_terrain_masks[shooter[UNIT_TYPE]] | other_players_bits[current_player] | HEX_OCCUPIED);
    int16_t enemy = 0;
    if (target_no < ORE_FIRST) {
        uint8_t owner = unit_record_at(target_no)[UNIT_OWNER];
        barred = (int16_t)(barred & ~player_bit[owner]);
        enemy = owner;
    }
    if (!(uint16_t)hex_flags_clear(*col, *row, barred))
        return 0;
    return hexes_in_range(*col, *row, skip_col, skip_row, skip2_col, skip2_row, enemy) < 2;
}

/* the shooter steps to (col, row) for its shot: one action point, *moved_out = 1 */
static void step_shooter(uint8_t *shooter, int16_t shooter_no, int16_t col, int16_t row, int16_t *moved_out)
{
    *moved_out = 1;
    unit_map[board_index((int8_t)shooter[UNIT_COL], (int8_t)shooter[UNIT_ROW])] = 0;
    unit_map[board_index(col, row)] = (uint8_t)shooter_no;
    shooter[UNIT_COL] = (uint8_t)col;
    shooter[UNIT_ROW] = (uint8_t)row;
    action_points--;
}

/* $14080: one shooter's shot at the target, which needs SHOT_ACTION_POINTS: in range from where it stands
 * (in_fire_range's answer), or else from the clicked hex next to it (shot_step_hex), stepping there first when
 * a point is left for the step */
int16_t check_fire_single(int16_t target_no, int16_t unused, int16_t shooter_no, int16_t x, int16_t y, int16_t target_col,
                          int16_t target_row, int16_t *moved_out)
{
    (void)unused;
    if (action_points < SHOT_ACTION_POINTS)
        return 0;
    uint8_t *shooter = unit_record_at(shooter_no);
    int16_t in_range = (int16_t)in_fire_range(shooter, (int8_t)shooter[UNIT_COL], (int8_t)shooter[UNIT_ROW], target_no, target_col, target_row);
    if (in_range)
        return in_range;
    int16_t col, row;
    if (!shot_step_hex(shooter, target_no, x, y, target_col, target_row, NO_HEX, NO_HEX, &col, &row) || action_points < SHOT_ACTION_POINTS + 1)
        return 0;
    in_range = (int16_t)in_fire_range(shooter, col, row, target_no, target_col, target_row);
    if (in_range)
        step_shooter(shooter, shooter_no, col, row, moved_out);
    return in_range;
}

/* both targets in range of the shooter at (col, row): in_fire_range for each, the answers summed in a word */
static int both_in_range(const uint8_t *shooter, int16_t col, int16_t row, int16_t target_no, int16_t target_col, int16_t target_row,
                         int16_t target2_no, int16_t target2_col, int16_t target2_row)
{
    int16_t first = (int16_t)in_fire_range(shooter, col, row, target_no, target_col, target_row);
    return (int16_t)(first + (int16_t)in_fire_range(shooter, col, row, target2_no, target2_col, target2_row)) == 2;
}

/* $14254: the shooter's shots at two targets (2 action points each): both in range from where it stands, or
 * from the clicked hex next to it, stepping there first when a point is left; returns 2, else 0 */
int16_t check_fire_pair(int16_t target_no, int16_t target2_no, int16_t unused, int16_t shooter_no, int16_t x, int16_t y,
                        int16_t target_col, int16_t target_row, int16_t target2_col, int16_t target2_row, int16_t *moved_out)
{
    (void)unused;
    if (action_points < 2 * SHOT_ACTION_POINTS)
        return 0;
    uint8_t *shooter = unit_record_at(shooter_no);
    if (both_in_range(shooter, (int8_t)shooter[UNIT_COL], (int8_t)shooter[UNIT_ROW], target_no, target_col, target_row, target2_no,
                      target2_col, target2_row))
        return 2;
    int16_t col, row;
    if (!shot_step_hex(shooter, target_no, x, y, target_col, target_row, target2_col, target2_row, &col, &row)
        || action_points < 2 * SHOT_ACTION_POINTS + 1
        || !both_in_range(shooter, col, row, target_no, target_col, target_row, target2_no, target2_col, target2_row))
        return 0;
    step_shooter(shooter, shooter_no, col, row, moved_out);
    return 2;
}

/* a shooter turned towards the target hex (ring_direction), one shot spent; its record back */
static uint8_t *aim_and_fire(int16_t shooter, int16_t col, int16_t row)
{
    uint8_t *unit = unit_record_at(shooter);
    unit[UNIT_FACING] = (uint8_t)ring_direction((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW], col, row);
    unit[UNIT_SHOTS]--;
    return unit;
}

/* $1448E: the shot's state set, both shooters turned and a shot spent each (the second first); then the target:
 * ore is noted as fire_victim; a unit is copied into record 0 and its hex noted, and the alliance between its
 * owner and the (first) shooter's owner broken both ways -- for a pontoon, the owner of what stands on it, and
 * nothing when that is empty or ore. Then destroy_item_at, and the shot's action points spent. */
void fire_at_target(int16_t target, int16_t shooter, int16_t shooter2, int16_t col, int16_t row)
{
    fire_active = 1;
    fire_step = FIRE_STEP_START;
    fire_col = col;
    fire_row = row;
    fire_timer = FIRE_TIMER_START;
    aim_and_fire(shooter2, col, row);
    const uint8_t *firer = aim_and_fire(shooter, col, row);
    if (target >= ORE_FIRST) {
        fire_victim_col = col;
        fire_victim_row = row;
        fire_victim = target;
    } else {
        const uint8_t *victim = unit_record_at(target);
        for (int byte = 0; byte < (1 << UNIT_RECORD_SHIFT); byte++)
            unit_table[byte] = victim[byte];
        int16_t victim_col = (int8_t)victim[UNIT_COL], victim_row = (int8_t)victim[UNIT_ROW];
        fire_victim_col = victim_col;
        fire_victim_row = victim_row;
        int broken = 1;
        if (victim[UNIT_TYPE] == PONTOON) {
            uint8_t above = unit_at(victim_col, victim_row);
            if (above && above < ORE_FIRST)
                victim = unit_record_at(above);
            else
                broken = 0;
        }
        if (broken) {
            uint8_t a = firer[UNIT_OWNER], b = victim[UNIT_OWNER];
            alliance_matrix[a][b] = 0;
            alliance_matrix[b][a] = 0;
        }
        fire_victim = 0;
    }
    destroy_item_at(LEGACY_IMAGE, col, row, target);
    action_points = (int16_t)(action_points - FIRE_COST);
}

#define CAPTURE_MESSAGE     "CAPTURE !"          /* the original's at $13A66, in TEXT */
#define CAPTURE_BONUS_POINTS 5                   /* the capturer's action points for the astronef */
#define TURRET_CAPTURED_FLAGS (FLAG_DESTROYED | FLAG_REBUILDABLE)   /* a captured astronef's turrets: down, rebuildable */

/* $13810: `astronef` (a record) taken by `new_owner` from `loser`: the alliance cell of the loser's astronef's owner
 * with itself cleared (both orders, the same cell); every unit in the loser's slot handed over (its turrets down and
 * rebuildable); one astronef fewer owned (out of the game at none), one more for the capturer; the astronef off the
 * unit map and loaded into the loser's own astronef; the tide, both stuck-flag passes, 5 action points. Then each
 * active player's held astronef slots listed (owned_astronef_slots), the screen saved, and: with one player left,
 * every slot's start-of-turn owner set to the capturer and end_of_game -- which never returns (the C returns after it,
 * at the harness's stop) -- else the fanfare, the owners recorded and "CAPTURE !"; the swap, the cursor back for a
 * human, a click or 4 s. */
void capture_astronef(uint8_t *astronef, int16_t new_owner, int16_t loser)
{
    uint8_t owner = unit_record_at(player_astronef[loser])[UNIT_OWNER];
    /* the original clears [owner][owner] and then [owner][owner] the other way round: one cell, written twice */
    alliance_matrix[owner][owner] = 0;
    uint8_t *unit = unit_first;
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += (1 << UNIT_RECORD_SHIFT))
        if (unit[UNIT_SLOT] == (uint16_t)loser && unit[UNIT_OWNER]) {
            unit[UNIT_OWNER] = (uint8_t)new_owner;
            if (unit[UNIT_TYPE] == TURRET)
                unit[UNIT_FLAGS] = TURRET_CAPTURED_FLAGS;
        }
    if (!--player_astronefs_owned[owner])
        player_active[owner] = 0;
    player_astronefs_owned[new_owner]++;
    int16_t col = (int8_t)astronef[UNIT_COL], row = (int8_t)astronef[UNIT_ROW];
    unit_map[board_index(col, row)] = 0;
    uint8_t *loser_ship = unit_record_at(player_astronef[loser]);
    load_unit_into(LEGACY_IMAGE, (int16_t)((int32_t)(astronef - unit_table) / (1 << UNIT_RECORD_SHIFT)), LEGACY_ADDRESS(loser_ship));
    apply_tide_to_board();
    update_unit_stuck_flags(LEGACY_IMAGE, new_owner);
    update_others_stuck_flags(LEGACY_IMAGE, new_owner);
    action_points = (int16_t)(action_points + CAPTURE_BONUS_POINTS);
    int16_t players = num_players, left = 0;
    for (int16_t player = 1; player <= players; player++) {
        if (!player_active[player])
            continue;
        left++;
        int16_t held = 0;
        for (int16_t slot = 1; slot <= players; slot++) {
            const uint8_t *ship = unit_record_at(player_astronef[slot]);
            if (ship[UNIT_OWNER] != (uint16_t)player)
                continue;
            owned_astronef_slots[player][held] = ship[UNIT_SLOT];
            held++;
        }
    }
    set_mouse_hidden(1);
    xbios_vsync(LEGACY_IMAGE);
    copy_32000_bytes(screen_front, screen_back);
    if (left == 1) {
        for (int16_t slot = 1; slot <= players; slot++)
            astronef_owner_at_start[slot] = new_owner;
        end_of_game();
        return;                                       /* the original never comes back (halt_reset_computer) */
    }
    sfx_13();
    record_astronef_owners(LEGACY_IMAGE);
    show_message(CAPTURE_MESSAGE);
    swap_screens();
    if (!player_is_computer[new_owner]) {
        set_mouse_hidden(0);
        xbios_vsync(LEGACY_IMAGE);
    }
    wait_click_or_4s(LEGACY_IMAGE);
}

/* $145F4: "ROBOT ?" over the screen (front copied to back, the bar, the swap), then the key's release and a new press
 * (last_key, which the IKBD interrupt writes: the release at the original's re-read of it, the press read as the
 * word's high byte); on ROBOT_KEY the current player becomes a computer (kind ROBOT_KIND) and timer_event ends the
 * turn, 1; any other key 0. human_turn_loop asks it on the same key. 0 too when the kit's cap ends a wait (the case
 * is void) */
uint32_t ask_robot_takeover(void)
{
    copy_32000_bytes(screen_front, screen_back);
    show_message(ROBOT_PROMPT);
    swap_screens();
    if (!sched_wait8(LOW_MEMORY, LEGACY_ADDRESS(&last_key), 0, ROBOT_KEY_UP_WAIT_PC))
        return 0;
    uint16_t key;
    do
        if (!sched_poll16(LOW_MEMORY, LEGACY_ADDRESS(&last_key), ROBOT_KEY_DOWN_WAIT_PC, &key))
            return 0;
    while (!(key >> 8));                         /* last_key is the word's high byte */
    if ((key >> 8) != ROBOT_KEY)
        return 0;
    player_is_computer[current_player] = ROBOT_KIND;
    timer_event = ROBOT_TIMER_EVENT;
    return 1;
}
