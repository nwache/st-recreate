/* The capture rules' neighbour scans and the stuck-flag refresh (src/board_setup.c, src/combat.c, src/ai_turn.c,
 * src/game.c), cut out by atari/release/test_fixes_host.py with the game's own step table and on-board tests
 * (hex_step_on_board, hex_on_board: the release's or the pinned original's, as the scans are). Every unit stands on
 * a real hex (refused otherwise). Even columns hold rows 0..23, odd ones 1..22; BOT is the bottom row 23. In the edge
 * and bottom scenes direction 0 is off the board, where the original's first test reads uninitialised stack: the
 * pinned N below are the C's, which takes it as (col, row), the target itself, empty for player 1. Prints:
 *   "edge count N" (bug 13): one tank of player 1 beside a target on the left edge, in a direction whose next is off
 *     the board -- the original counted it again for that off-board direction, so N = 2: a capture with one unit;
 *   "bottom count N" (bug F through 13): one tank on (BOTTOM_COL, BOT) below a target on (BOTTOM_COL, BOT - 1) -- the original's step
 *     test refuses that direction 1, so N = 0;
 *   "barge count N" (bug E): one tank beside both hexes of a barge mid-board, found from the second hex in a
 *     direction other than 0 -- the original's duplicate test read listed[dir], so N = 2;
 *   "edge barge count N" (bug 13 in the pair scan): a barge on (0, 8)-(0, 9), one tank on (0, 7) beside the first
 *     hex only -- the original's off-board direction 5 re-tested it, so N = 2;
 *   "far astronef N" (bug 14): a tank on (BOTTOM_COL, BOT), an astronef with no turret left on (BOTTOM_COL, 0),
 *     where direction 0's off-board step lands in the column-major map -- N its unit number when found;
 *   "near astronef N": the same tank with the astronef on its real neighbour (BOTTOM_COL, BOT - 1), direction 4 --
 *     found by both builds after the off-board directions 0 to 2 (3 too in the release, a half hex): a scan stopping
 *     at the first off-board step would miss it;
 *   "orient edge F, orient ore F" (bug 14): an astronef on (BOTTOM_COL, BOT) with a turret on (BOTTOM_COL, 0), where
 *     direction 0 wraps,
 *     and one mid-board with ore in direction 0 whose number reads a turret-shaped record -- F its facing (1 unless a
 *     real turret stands there);
 *   "others refreshed P..." (bug 15): update_others_stuck_flags(2) with three players: the players refreshed. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "machine.h"
#include "world_state.h"
#include "players.h"
#include "hex.h"

#define RECORDS     256
#define TANK_NO     10
#define TANK2_NO    11
#define BARGE_NO    12
#define ASTRONEF_NO 13
#define BOT         (BOARD_ROWS - 1)
#define BOTTOM_COL  4           /* an even column: its bottom row BOT is a real hex; direction 0 from it wraps to row 0 */

uint8_t *unit_table, *unit_map;
int16_t player_active[MAX_PLAYERS + 1], num_players;
static uint8_t records[RECORDS << UNIT_RECORD_SHIFT];
static uint8_t map_area[BOARD_HEXES];
static int refreshed[8], refreshes;

int16_t count_turrets_left(int16_t player) { (void)player; return 0; }
void update_unit_stuck_flags(int16_t player) { refreshed[refreshes++] = player; }

static void require(int ok, const char *what)
{
    if (!ok) {
        printf("scene refused: %s\n", what);
        exit(1);
    }
}

static uint8_t *place(int16_t unit_no, int16_t type, int16_t owner, int16_t col, int16_t row)
{
    require((int)hex_on_board(col, row), "a unit off the board");
    uint8_t *unit = unit_record_at(unit_no);
    unit[UNIT_TYPE] = (uint8_t)type, unit[UNIT_OWNER] = (uint8_t)owner, unit[UNIT_SLOT] = (uint8_t)owner;
    unit[UNIT_COL] = (uint8_t)col, unit[UNIT_ROW] = (uint8_t)row, unit[UNIT_FLAGS] = 0;
    unit_map[board_index(col, row)] = (uint8_t)unit_no;
    return unit;
}

static void clear(void)
{
    memset(records, 0, sizeof records), memset(map_area, 0, sizeof map_area);
}

/* the hex one step from (col, row) in direction dir, for a scene */
static void neighbour_of(int16_t col, int16_t row, int16_t dir, int16_t *next_col, int16_t *next_row)
{
    *next_col = col, *next_row = row;
    hex_neighbour(next_col, next_row, dir);
}

/* is (col2, row2) one step from (col, row)? */
static int beside(int16_t col, int16_t row, int16_t col2, int16_t row2)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        int16_t next_col, next_row;
        neighbour_of(col, row, dir, &next_col, &next_row);
        if (next_col == col2 && next_row == row2)
            return 1;
    }
    return 0;
}

int main(void)
{
    unit_table = records, unit_map = map_area;
    int16_t slot = 0, c, r;

    /* the wrapped step the far-astronef and orient scenes use: direction 0 from (BOTTOM_COL, BOT) is off the board, and
     * lands on (BOTTOM_COL, 0) in the column-major map */
    neighbour_of(BOTTOM_COL, BOT, 0, &c, &r);
    require(!hex_on_board(c, r) && board_index(c, r) == board_index(BOTTOM_COL, 0), "direction 0 from the bottom wraps");

    /* 13: a target on the left edge; a direction on the board followed by one off it */
    clear();
    int16_t col = 0, row = 8, edge = -1;
    for (int16_t dir = 0; dir + 1 < HEX_DIRECTIONS && edge < 0; dir++)
        if (hex_step_on_board(col, row, dir) && !hex_step_on_board(col, row, (int16_t)(dir + 1)))
            edge = dir;
    require(edge >= 0, "an on-board direction followed by an off-board one");
    neighbour_of(col, row, edge, &c, &r);
    place(TANK_NO, TANK, 1, c, r);
    printf("edge count %d\n", count_adjacent_combat_units(1, col, row, &slot));

    /* F: the tank straight below its target, on an even column's bottom row */
    clear();
    place(TANK_NO, TANK, 1, BOTTOM_COL, BOT);
    printf("bottom count %d\n", count_adjacent_combat_units(1, BOTTOM_COL, BOT - 1, &slot));

    /* E: a barge at A and B; a tank beside both, reached from B in a direction other than 0 */
    clear();
    int16_t a_col = 10, a_row = 10, b_col, b_row;
    neighbour_of(a_col, a_row, 2, &b_col, &b_row);
    int placed = 0;
    for (int16_t from_b = 1; from_b < HEX_DIRECTIONS && !placed; from_b++) {
        int16_t u_col, u_row;
        neighbour_of(b_col, b_row, from_b, &u_col, &u_row);
        if (u_col == a_col && u_row == a_row)
            continue;
        for (int16_t from_a = 0; from_a < HEX_DIRECTIONS && !placed; from_a++) {
            int16_t v_col, v_row;
            neighbour_of(a_col, a_row, from_a, &v_col, &v_row);
            if (v_col == u_col && v_row == u_row)
                place(TANK_NO, TANK, 1, u_col, u_row), placed = 1;
        }
    }
    require(placed, "a hex beside both barge hexes");
    place(BARGE_NO, BARGE, 2, a_col, a_row);
    unit_map[board_index(b_col, b_row)] = BARGE_NO;
    printf("barge count %d\n", count_combat_units_next_to_pair(1, a_col, a_row, b_col, b_row, &slot));

    /* 13 in the pair scan: the barge on the left edge, (0, 8) and the hex below; the tank above its first hex only,
     * the direction before an off-board one */
    clear();
    neighbour_of(0, 8, 1, &c, &r);
    require(c == 0 && r == 9 && hex_step_on_board(0, 8, 4) && !hex_step_on_board(0, 8, 5), "the edge barge's hexes");
    neighbour_of(0, 8, 4, &c, &r);
    require(c == 0 && r == 7 && !beside(0, 7, 0, 9), "the tank beside the first barge hex only");
    place(BARGE_NO, BARGE, 2, 0, 8);
    unit_map[board_index(0, 9)] = BARGE_NO;
    place(TANK_NO, TANK, 1, 0, 7);
    printf("edge barge count %d\n", count_combat_units_next_to_pair(1, 0, 8, 0, 9, &slot));

    /* 14: an astronef where an off-board step wraps, then on a real neighbour */
    clear();
    place(TANK2_NO, TANK, 1, BOTTOM_COL, BOT);
    place(ASTRONEF_NO, ASTRONEF, 2, BOTTOM_COL, 0);
    printf("far astronef %d\n", find_capturable_astronef(BOTTOM_COL, BOT));
    clear();
    place(TANK2_NO, TANK, 1, BOTTOM_COL, BOT);
    place(ASTRONEF_NO, ASTRONEF, 2, BOTTOM_COL, BOT - 1);
    printf("near astronef %d\n", find_capturable_astronef(BOTTOM_COL, BOT));

    /* 14: orient_astronef where direction 0 wraps onto a turret, then beside ore */
    clear();
    uint8_t *astronef = place(ASTRONEF_NO, ASTRONEF, 1, BOTTOM_COL, BOT);
    place(TANK_NO, TURRET, 2, BOTTOM_COL, 0);
    orient_astronef(astronef);
    int facing_edge = astronef[UNIT_FACING];
    clear();
    astronef = place(ASTRONEF_NO, ASTRONEF, 1, 10, 10);
    neighbour_of(10, 10, 0, &c, &r);
    unit_map[board_index(c, r)] = ORE_FIRST;
    unit_record_at(ORE_FIRST)[UNIT_TYPE] = TURRET;               /* what the record past the table happens to hold */
    orient_astronef(astronef);
    printf("orient edge %d, orient ore %d\n", facing_edge, astronef[UNIT_FACING]);

    /* 15 */
    num_players = 3;
    for (int16_t p = 1; p <= num_players; p++)
        player_active[p] = 1;
    update_others_stuck_flags(2);
    printf("others refreshed");
    for (int n = 0; n < refreshes; n++)
        printf(" %d", refreshed[n]);
    printf("\n");
    return 0;
}
