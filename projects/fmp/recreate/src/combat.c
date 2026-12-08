/* combat module helpers, verified against the original by test/test_catalog.py (gen_players.py). */
#include "machine.h"
#include "players.h"
#include "hex.h"
#include "cargo.h"
#include "units.h"
#include "tos.h"
#include "screen.h"
#include "text.h"
#include "cursor.h"
#include "gfx.h"
#include "misc.h"
#include "sound.h"
#include "scores.h"
#include "sched.h"

/* $13B06: the player index is multiplied as a signed word (muls.w #6) */
int16_t count_turrets_left(uint8_t *image, int16_t player)
{
    int16_t left = 0;
    for (int16_t i = 0; i < TURRETS_PER_ASTRONEF; i++) {
        uint32_t entry = PLAYER_TURRETS + (uint32_t)((int32_t)player * PLAYER_TURRET_STRIDE + i * 2);
        if (!(image[unit_record(image, (int16_t)be16(image + entry)) + UNIT_FLAGS] & FLAG_DESTROYED))
            left++;
    }
    return left;
}

/* $13BA2: the facing of `to` seen from `from`, through the 37-entry ring table (the centre included);
 * NO_FACING when `to` is not in it */
int16_t ring_direction(uint8_t *image, int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row)
{
    uint32_t rows = (from_col & 1) ? RING_ROW_DELTAS_ODD : RING_ROW_DELTAS_EVEN;
    for (int16_t i = 0; i < RING_ENTRIES; i++)
        if ((int16_t)(from_col + (int8_t)image[RING_COL_DELTAS + (uint32_t)i]) == to_col
            && (int16_t)(from_row + (int8_t)image[rows + (uint32_t)i]) == to_row)
            return (int8_t)image[RING_FACINGS + (uint32_t)i];
    return NO_FACING;
}

/* $13F78: the unit, if it is the current player's, not stuck, a combat type (<= turret, unsigned) and
 * has at least `shots` shots left (compared unsigned); else 0. A negative unit number passes the range
 * test and indexes before the table, as in the original. */
int16_t ready_shooter(uint8_t *image, int16_t unit_no, int16_t shots)
{
    if (unit_no == 0 || unit_no >= ORE_FIRST)
        return 0;
    uint32_t unit = be32(image + UNIT_TABLE_PTR) + (uint32_t)((int32_t)unit_no << UNIT_RECORD_SHIFT);
    if (image[unit + UNIT_OWNER] != be16(image + CURRENT_PLAYER) || (image[unit + UNIT_FLAGS] & FLAG_STUCK)
        || image[unit + UNIT_TYPE] > TURRET || image[unit + UNIT_SHOTS] < (uint16_t)shots)
        return 0;
    return unit_no;
}

/* $13B52: the unit_map byte under the screen point (screen_to_hex, then the hex's byte) */
uint32_t unit_at_screen(uint8_t *image, int16_t x, int16_t y, uint32_t col_out, uint32_t row_out, int16_t strip_origin)
{
    screen_to_hex(x, y, LEGACY_WORD(image, col_out), LEGACY_WORD(image, row_out), strip_origin);
    int32_t hex = (int32_t)(int16_t)be16(image + col_out) * BOARD_ROWS + (int16_t)be16(image + row_out);
    return image[be32(image + UNIT_MAP_PTR) + (uint32_t)hex];
}

/* $13FD2: in_shot_range from (col, row) to the target hex -- for a barge (units 0x31..0x34), to either of
 * its two hexes instead */
uint32_t in_fire_range(uint8_t *image, uint32_t shooter, int16_t col, int16_t row, int16_t target_no,
                       int16_t target_col, int16_t target_row)
{
    if (target_no >= BARGE_FIRST && target_no < BARGE_END) {
        uint32_t barge = unit_record(image, target_no);
        return (uint16_t)in_shot_range(image, shooter, col, row, (int8_t)image[barge + UNIT_COL],
                                       (int8_t)image[barge + UNIT_ROW])
            || (uint16_t)in_shot_range(image, shooter, col, row, (int8_t)image[barge + UNIT_COL2],
                                       (int8_t)image[barge + UNIT_ROW2]);
    }
    return (uint16_t)in_shot_range(image, shooter, col, row, target_col, target_row) != 0;
}

/* $13E74: can the shooter fire at the target (a unit, or >= 0xf0 a hex item at (col, row))? It needs
 * `shots` shots left (unsigned); never at a destroyed turret, an astronef hull or the current player's own
 * unit; a barge is in range by either hex */
uint32_t can_fire_at(uint8_t *image, int16_t target_no, int16_t shooter_no, int16_t col, int16_t row, int16_t shots)
{
    if (image[unit_record(image, shooter_no) + UNIT_SHOTS] < (uint16_t)shots || target_no == 0)
        return 0;
    if (target_no >= ORE_FIRST)
        return (uint16_t)hex_in_fire_range(image, shooter_no, col, row) != 0;
    uint32_t target = unit_record(image, target_no);
    uint8_t type = image[target + UNIT_TYPE];
    if ((type == TURRET && (image[target + UNIT_FLAGS] & FLAG_DESTROYED)) || type == ASTRONEF
        || image[target + UNIT_OWNER] == be16(image + CURRENT_PLAYER))
        return 0;
    if (type == BARGE)
        return (uint16_t)hex_in_fire_range(image, shooter_no, (int8_t)image[target + UNIT_COL],
                                           (int8_t)image[target + UNIT_ROW])
            || (uint16_t)hex_in_fire_range(image, shooter_no, (int8_t)image[target + UNIT_COL2],
                                           (int8_t)image[target + UNIT_ROW2]);
    return (uint16_t)hex_in_fire_range(image, shooter_no, col, row) != 0;
}

/* $13A70: the unit number of an astronef (or one of its turrets) next to (col, row) whose turrets are all
 * destroyed, else 0. Every direction is stepped, on the board or not. */
int16_t find_capturable_astronef(uint8_t *image, int16_t col, int16_t row)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        int16_t next_col = col, next_row = row;
        hex_neighbour(&next_col, &next_row, dir);
        int16_t occupant = image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)next_col * BOARD_ROWS + next_row)];
        if (occupant == 0 || occupant >= ORE_FIRST)
            continue;
        uint32_t unit = unit_record(image, occupant);
        if ((image[unit + UNIT_TYPE] == TURRET || image[unit + UNIT_TYPE] == ASTRONEF)
            && count_turrets_left(image, image[unit + UNIT_SLOT]) == 0)
            return occupant;
    }
    return 0;
}

/* the hex a shooter may step to before firing (check_fire_single / _pair): the clicked one, next to the
 * shooter, enterable (its type's barred flags, the other players' bits less the target owner's,
 * HEX_OCCUPIED), and covered by fewer than two of the target owner's units */
static int shot_step_hex(uint8_t *image, uint32_t shooter, int16_t target_no, int16_t x, int16_t y, int16_t skip_col,
                         int16_t skip_row, int16_t skip2_col, int16_t skip2_row, int16_t *col, int16_t *row)
{
    hex_at_screen(x, y, (int16_t)be16(image + VIEW_COL), col, row);
    if (!(uint16_t)hexes_adjacent(*col, *row, (int8_t)image[shooter + UNIT_COL], (int8_t)image[shooter + UNIT_ROW]))
        return 0;
    uint16_t current = be16(image + CURRENT_PLAYER);
    int16_t barred = (int16_t)(be16(image + TYPE_BARRED_HEX_FLAGS + 2u * image[shooter + UNIT_TYPE])
                               | be16(image + (OTHER_PLAYERS_BITS + (uint32_t)((int32_t)(int16_t)current * 2))) | HEX_OCCUPIED);
    int16_t enemy = 0;
    if (target_no < ORE_FIRST) {
        uint8_t owner = image[unit_record(image, target_no) + UNIT_OWNER];
        barred = (int16_t)(barred & ~be16(image + PLAYER_BIT + 2u * owner));
        enemy = owner;
    }
    if (!(uint16_t)hex_flags_clear(*col, *row, barred))
        return 0;
    return hexes_in_range(image, *col, *row, skip_col, skip_row, skip2_col, skip2_row, enemy) < 2;
}

/* the shooter steps to (col, row) for its shot: one action point, *moved_out = 1 */
static void step_shooter(uint8_t *image, uint32_t shooter, int16_t shooter_no, int16_t col, int16_t row, uint32_t moved_out)
{
    uint32_t unit_map = be32(image + UNIT_MAP_PTR);
    wr16(image + moved_out, 1);
    image[unit_map + (uint32_t)((int32_t)(int8_t)image[shooter + UNIT_COL] * BOARD_ROWS + (int8_t)image[shooter + UNIT_ROW])] = 0;
    image[unit_map + (uint32_t)((int32_t)col * BOARD_ROWS + row)] = (uint8_t)shooter_no;
    image[shooter + UNIT_COL] = (uint8_t)col;
    image[shooter + UNIT_ROW] = (uint8_t)row;
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - 1));
}

/* $14080: one shooter's shot at the target, which needs SHOT_ACTION_POINTS: in range from where it stands
 * (in_fire_range's answer), or else from the clicked hex next to it (shot_step_hex), stepping there first when
 * a point is left for the step */
int16_t check_fire_single(uint8_t *image, int16_t target_no, int16_t unused, int16_t shooter_no, int16_t x, int16_t y,
                          int16_t target_col, int16_t target_row, uint32_t moved_out)
{
    (void)unused;
    if ((int16_t)be16(image + ACTION_POINTS) < SHOT_ACTION_POINTS)
        return 0;
    uint32_t shooter = unit_record(image, shooter_no);
    int16_t in_range = (int16_t)in_fire_range(image, shooter, (int8_t)image[shooter + UNIT_COL], (int8_t)image[shooter + UNIT_ROW],
                                              target_no, target_col, target_row);
    if (in_range)
        return in_range;
    int16_t col, row;
    if (!shot_step_hex(image, shooter, target_no, x, y, target_col, target_row, NO_HEX, NO_HEX, &col, &row)
        || (int16_t)be16(image + ACTION_POINTS) < SHOT_ACTION_POINTS + 1)
        return 0;
    in_range = (int16_t)in_fire_range(image, shooter, col, row, target_no, target_col, target_row);
    if (in_range)
        step_shooter(image, shooter, shooter_no, col, row, moved_out);
    return in_range;
}

/* both targets in range of the shooter at (col, row): in_fire_range for each, the answers summed in a word */
static int both_in_range(uint8_t *image, uint32_t shooter, int16_t col, int16_t row, int16_t target_no, int16_t target_col,
                         int16_t target_row, int16_t target2_no, int16_t target2_col, int16_t target2_row)
{
    int16_t first = (int16_t)in_fire_range(image, shooter, col, row, target_no, target_col, target_row);
    return (int16_t)(first + (int16_t)in_fire_range(image, shooter, col, row, target2_no, target2_col, target2_row)) == 2;
}

/* $14254: the shooter's shots at two targets (2 action points each): both in range from where it stands, or
 * from the clicked hex next to it, stepping there first when a point is left; returns 2, else 0 */
int16_t check_fire_pair(uint8_t *image, int16_t target_no, int16_t target2_no, int16_t unused, int16_t shooter_no,
                        int16_t x, int16_t y, int16_t target_col, int16_t target_row, int16_t target2_col,
                        int16_t target2_row, uint32_t moved_out)
{
    (void)unused;
    if ((int16_t)be16(image + ACTION_POINTS) < 2 * SHOT_ACTION_POINTS)
        return 0;
    uint32_t shooter = unit_record(image, shooter_no);
    if (both_in_range(image, shooter, (int8_t)image[shooter + UNIT_COL], (int8_t)image[shooter + UNIT_ROW], target_no,
                      target_col, target_row, target2_no, target2_col, target2_row))
        return 2;
    int16_t col, row;
    if (!shot_step_hex(image, shooter, target_no, x, y, target_col, target_row, target2_col, target2_row, &col, &row)
        || (int16_t)be16(image + ACTION_POINTS) < 2 * SHOT_ACTION_POINTS + 1
        || !both_in_range(image, shooter, col, row, target_no, target_col, target_row, target2_no, target2_col, target2_row))
        return 0;
    step_shooter(image, shooter, shooter_no, col, row, moved_out);
    return 2;
}

/* a shooter turned towards the target hex (ring_direction), one shot spent; its record back */
static uint32_t aim_and_fire(uint8_t *image, int16_t shooter, int16_t col, int16_t row)
{
    uint32_t unit = unit_record(image, shooter);
    image[unit + UNIT_FACING] = (uint8_t)ring_direction(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW], col, row);
    image[unit + UNIT_SHOTS]--;
    return unit;
}

/* $1448E: the shot's state set, both shooters turned and a shot spent each (the second first); then the target:
 * ore is noted as FIRE_VICTIM; a unit is copied into record 0 and its hex noted, and the alliance between its
 * owner and the (first) shooter's owner broken both ways -- for a pontoon, the owner of what stands on it, and
 * nothing when that is empty or ore. Then destroy_item_at, and the shot's action points spent. */
void fire_at_target(uint8_t *image, int16_t target, int16_t shooter, int16_t shooter2, int16_t col, int16_t row)
{
    wr16(image + FIRE_ACTIVE, 1);
    wr16(image + FIRE_STEP, (uint16_t)FIRE_STEP_START);
    wr16(image + FIRE_COL, (uint16_t)col);
    wr16(image + FIRE_ROW, (uint16_t)row);
    wr16(image + FIRE_TIMER, FIRE_TIMER_START);
    aim_and_fire(image, shooter2, col, row);
    uint32_t firer = aim_and_fire(image, shooter, col, row);
    if (target >= ORE_FIRST) {
        wr16(image + FIRE_VICTIM_COL, (uint16_t)col);
        wr16(image + FIRE_VICTIM_ROW, (uint16_t)row);
        wr16(image + FIRE_VICTIM, (uint16_t)target);
    } else {
        uint32_t victim = unit_record(image, target), scratch = be32(image + UNIT_TABLE_PTR);
        for (uint32_t byte = 0; byte < (1u << UNIT_RECORD_SHIFT); byte++)
            image[scratch + byte] = image[victim + byte];
        int16_t victim_col = (int8_t)image[victim + UNIT_COL], victim_row = (int8_t)image[victim + UNIT_ROW];
        wr16(image + FIRE_VICTIM_COL, (uint16_t)victim_col);
        wr16(image + FIRE_VICTIM_ROW, (uint16_t)victim_row);
        int broken = 1;
        if (image[victim + UNIT_TYPE] == PONTOON) {
            uint8_t above = image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)victim_col * BOARD_ROWS + victim_row)];
            if (above && above < ORE_FIRST)
                victim = unit_record(image, above);
            else
                broken = 0;
        }
        if (broken) {
            uint8_t a = image[firer + UNIT_OWNER], b = image[victim + UNIT_OWNER];
            wr16(image + ALLIANCE_MATRIX + (uint32_t)a * ALLIANCE_ROW_BYTES + 2u * b, 0);
            wr16(image + ALLIANCE_MATRIX + (uint32_t)b * ALLIANCE_ROW_BYTES + 2u * a, 0);
        }
        wr16(image + FIRE_VICTIM, 0);
    }
    destroy_item_at(image, col, row, target);
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - FIRE_COST));
}

#define CAPTURE_MESSAGE     FMP_ADDR(0x13a66u)   /* "CAPTURE !", in TEXT */
#define CAPTURE_BONUS_POINTS 5                   /* the capturer's action points for the astronef */
#define TURRET_CAPTURED_FLAGS (FLAG_DESTROYED | FLAG_REBUILDABLE)   /* a captured astronef's turrets: down, rebuildable */

/* $13810: `astronef` (a record) taken by `new_owner` from `loser`: the alliance cell of the loser's astronef's owner
 * with itself cleared (both orders, the same cell); every unit in the loser's slot handed over (its turrets down and
 * rebuildable); one astronef fewer owned (out of the game at none), one more for the capturer; the astronef off the
 * unit map and loaded into the loser's own astronef; the tide, both stuck-flag passes, 5 action points. Then each
 * active player's held astronef slots listed (OWNED_ASTRONEF_SLOTS), the screen saved, and: with one player left,
 * every slot's start-of-turn owner set to the capturer and end_of_game -- which never returns (the C returns after it,
 * at the harness's stop) -- else the fanfare, the owners recorded and "CAPTURE !"; the swap, the cursor back for a
 * human, a click or 4 s. */
void capture_astronef(uint8_t *image, uint32_t astronef, int16_t new_owner, int16_t loser)
{
    uint32_t loser_ship = unit_record(image, (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)loser * 2))));
    uint8_t owner = image[loser_ship + UNIT_OWNER];
    /* the original clears [owner][owner] and then [owner][owner] the other way round: one cell, written twice */
    wr16(image + (ALLIANCE_MATRIX + (uint32_t)owner * ALLIANCE_ROW_BYTES + (uint32_t)owner * 2), 0);
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += (1 << UNIT_RECORD_SHIFT))
        if (image[unit + UNIT_SLOT] == (uint16_t)loser && image[unit + UNIT_OWNER]) {
            image[unit + UNIT_OWNER] = (uint8_t)new_owner;
            if (image[unit + UNIT_TYPE] == TURRET)
                image[unit + UNIT_FLAGS] = TURRET_CAPTURED_FLAGS;
        }
    uint32_t owned = ASTRONEFS_OWNED + (uint32_t)owner * 2;
    wr16(image + owned, (uint16_t)(be16(image + owned) - 1));
    if (!be16(image + owned))
        wr16(image + (PLAYER_ACTIVE + (uint32_t)owner * 2), 0);
    owned = ASTRONEFS_OWNED + (uint32_t)((int32_t)new_owner * 2);
    wr16(image + owned, (uint16_t)(be16(image + owned) + 1));
    int16_t col = (int8_t)image[astronef + UNIT_COL], row = (int8_t)image[astronef + UNIT_ROW];
    image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)] = 0;
    loser_ship = unit_record(image, (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)loser * 2))));
    load_unit_into(image, (int16_t)(((int32_t)(astronef - be32(image + UNIT_TABLE_PTR))) / (1 << UNIT_RECORD_SHIFT)), loser_ship);
    apply_tide_to_board(image);
    update_unit_stuck_flags(image, new_owner);
    update_others_stuck_flags(image, new_owner);
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) + CAPTURE_BONUS_POINTS));
    int16_t players = (int16_t)be16(image + NUM_PLAYERS), left = 0;
    for (int16_t player = 1; player <= players; player++) {
        if (!be16(image + (PLAYER_ACTIVE + (uint32_t)((int32_t)player * 2))))
            continue;
        left++;
        int16_t held = 0;
        for (int16_t slot = 1; slot <= players; slot++) {
            uint32_t ship = unit_record(image, (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)slot * 2))));
            if (image[ship + UNIT_OWNER] != (uint16_t)player)
                continue;
            wr16(image + (OWNED_ASTRONEF_SLOTS + (uint32_t)((int32_t)player * OWNED_SLOTS_STRIDE + held * 2)), image[ship + UNIT_SLOT]);
            held++;
        }
    }
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    if (left == 1) {
        for (int16_t slot = 1; slot <= players; slot++)
            wr16(image + (ASTRONEF_OWNER_AT_TURN_START + (uint32_t)((int32_t)slot * 2)), (uint16_t)new_owner);
        end_of_game(image);
        return;                                       /* the original never comes back (halt_reset_computer) */
    }
    sfx_13(image);
    record_astronef_owners(image);
    show_message(image, CAPTURE_MESSAGE);
    swap_screens(image);
    if (!be16(image + (PLAYER_KIND + (uint32_t)((int32_t)new_owner * 2)))) {
        set_mouse_hidden(image, 0);
        xbios_vsync(image);
    }
    wait_click_or_4s(image);
}

/* $145F4: "ROBOT ?" over the screen (front copied to back, the bar, the swap), then the key's release and a new press
 * (LAST_KEY, which the IKBD interrupt writes: the release at the original's re-read of it, the press read as the
 * word's high byte); on ROBOT_KEY the current player becomes a computer (PLAYER_KIND 1) and TIMER_EVENT ends the turn,
 * 1; any other key 0. human_turn_loop asks it on the same key. 0 too when the kit's cap ends a wait (the case is void) */
uint32_t ask_robot_takeover(uint8_t *image)
{
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    show_message(image, ROBOT_PROMPT);
    swap_screens(image);
    if (!sched_wait8(image, LAST_KEY, 0, ROBOT_KEY_UP_WAIT_PC))
        return 0;
    uint16_t key;
    do
        if (!sched_poll16(image, LAST_KEY, ROBOT_KEY_DOWN_WAIT_PC, &key))
            return 0;
    while (!(key >> 8));                         /* LAST_KEY is the word's high byte */
    if ((key >> 8) != ROBOT_KEY)
        return 0;
    wr16(image + (PLAYER_KIND + 2u * (uint32_t)(int32_t)(int16_t)be16(image + CURRENT_PLAYER)), ROBOT_KIND);
    wr16(image + TIMER_EVENT, ROBOT_TIMER_EVENT);
    return 1;
}
