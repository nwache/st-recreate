/* The capture rules' neighbour scans and the stuck-flag refresh (src/board_setup.c, src/combat.c, src/ai_turn.c,
 * src/game.c), cut out by atari/release/test_fixes_host.py, on a host board with the game's own step table. Each
 * scene is found from the board's geometry, not hand-placed. Prints:
 *   "edge count N" (bug 13): one tank of player 1 beside a target on the left edge, in a direction whose next is off
 *     the board -- the original counted it again for that off-board direction, so N >= 2: a capture with one unit;
 *   "barge count N" (bug E): one tank beside both hexes of a barge, found from the second hex in a direction other
 *     than 0 -- the original's duplicate test read listed[dir], so N = 2;
 *   "far astronef N" (bug 14): a unit on the top row, an astronef with no turret left where an off-board step wraps
 *     the column-major map (the previous column's bottom row) -- N its unit number when found;
 *   "orient edge F, orient ore F" (bug 14): an astronef on the top row with a turret where direction 0 wraps, and one
 *     in the middle with ore in direction 0 whose number reads a turret-shaped record -- F its facing (1 unless a real
 *     turret stands there);
 *   "others refreshed P..." (bug 15): update_others_stuck_flags(2) with three players: the players refreshed. */
#include <stdint.h>
#include <stdio.h>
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

uint8_t *unit_table, *unit_map;
int16_t player_active[MAX_PLAYERS + 1], num_players;
static uint8_t records[RECORDS << UNIT_RECORD_SHIFT];
static uint8_t map_area[BOARD_COLS * BOARD_ROWS + 2 * BOARD_ROWS];   /* a column's margin each side for wrapped steps */
static int refreshed[8], refreshes;

uint32_t hex_step_on_board(int16_t col, int16_t row, int16_t dir)
{
    hex_neighbour(&col, &row, dir);
    return col >= 0 && col < BOARD_COLS && row >= 0 && row < BOARD_ROWS;
}
int16_t count_turrets_left(int16_t player) { (void)player; return 0; }
void update_unit_stuck_flags(int16_t player) { refreshed[refreshes++] = player; }

static uint8_t *place(int16_t unit_no, int16_t type, int16_t owner, int16_t col, int16_t row)
{
    uint8_t *unit = unit_record_at(unit_no);
    unit[UNIT_TYPE] = (uint8_t)type, unit[UNIT_OWNER] = (uint8_t)owner, unit[UNIT_SLOT] = (uint8_t)owner;
    unit[UNIT_COL] = (uint8_t)col, unit[UNIT_ROW] = (uint8_t)row, unit[UNIT_FLAGS] = 0;
    unit_map[board_index(col, row)] = (uint8_t)unit_no;          /* row -1 or BOARD_ROWS: the wrapped cell */
    return unit;
}

static void clear(void)
{
    memset(records, 0, sizeof records), memset(map_area, 0, sizeof map_area);
}

int main(void)
{
    unit_table = records, unit_map = map_area + BOARD_ROWS;
    int16_t slot = 0;

    /* 13: a target on the left edge; a direction on the board followed by one off it */
    clear();
    int16_t col = 0, row = 8, edge = -1;
    for (int16_t dir = 0; dir + 1 < HEX_DIRECTIONS && edge < 0; dir++)
        if (hex_step_on_board(col, row, dir) && !hex_step_on_board(col, row, (int16_t)(dir + 1)))
            edge = dir;
    int16_t c = col, r = row;
    hex_neighbour(&c, &r, edge);
    place(TANK_NO, TANK, 1, c, r);
    printf("edge count %d\n", count_adjacent_combat_units(1, col, row, &slot));

    /* E: a barge at A and B; a tank beside both, reached from B in a direction other than 0 */
    clear();
    int16_t a_col = 10, a_row = 10, b_col = 10, b_row = 10;
    hex_neighbour(&b_col, &b_row, 2);
    int placed = 0;
    for (int16_t from_b = 1; from_b < HEX_DIRECTIONS && !placed; from_b++) {
        int16_t u_col = b_col, u_row = b_row;
        hex_neighbour(&u_col, &u_row, from_b);
        if (u_col == a_col && u_row == a_row)
            continue;
        for (int16_t from_a = 0; from_a < HEX_DIRECTIONS && !placed; from_a++) {
            int16_t v_col = a_col, v_row = a_row;
            hex_neighbour(&v_col, &v_row, from_a);
            if (v_col == u_col && v_row == u_row)
                place(TANK_NO, TANK, 1, u_col, u_row), placed = 1;
        }
    }
    place(BARGE_NO, BARGE, 2, a_col, a_row);
    unit_map[board_index(b_col, b_row)] = BARGE_NO;
    printf("barge count %d\n", count_combat_units_next_to_pair(1, a_col, a_row, b_col, b_row, &slot));

    /* 14: a unit on the top row; an astronef where an off-board step wraps */
    clear();
    col = 5, row = 0;
    int16_t wrap_col = -1, wrap_row = 0;
    for (int16_t dir = 0; dir < HEX_DIRECTIONS && wrap_col < 0; dir++)
        if (!hex_step_on_board(col, row, dir)) {
            int16_t w_col = col, w_row = row;
            hex_neighbour(&w_col, &w_row, dir);
            if (w_col >= 0 && w_col < BOARD_COLS)
                wrap_col = w_col, wrap_row = w_row;
        }
    place(TANK2_NO, TANK, 1, col, row);
    place(ASTRONEF_NO, ASTRONEF, 2, wrap_col, wrap_row);
    printf("far astronef %d\n", find_capturable_astronef(col, row));

    /* 14: orient_astronef at an edge where direction 0 wraps, then beside ore */
    clear();
    static const int16_t edges[4][2] = {{5, 0}, {5, BOARD_ROWS - 1}, {0, 5}, {BOARD_COLS - 1, 5}};
    int16_t edge_col = 5, edge_row = 0;
    for (int e = 0; e < 4; e++)
        if (!hex_step_on_board(edges[e][0], edges[e][1], 0)) {
            edge_col = edges[e][0], edge_row = edges[e][1];
            break;
        }
    uint8_t *astronef = place(ASTRONEF_NO, ASTRONEF, 1, edge_col, edge_row);
    int16_t t_col = edge_col, t_row = edge_row;
    hex_neighbour(&t_col, &t_row, 0);
    place(TANK_NO, TURRET, 2, t_col, t_row);
    orient_astronef(astronef);
    int facing_edge = astronef[UNIT_FACING];
    clear();
    astronef = place(ASTRONEF_NO, ASTRONEF, 1, 10, 10);
    t_col = 10, t_row = 10;
    hex_neighbour(&t_col, &t_row, 0);
    unit_map[board_index(t_col, t_row)] = ORE_FIRST;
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
