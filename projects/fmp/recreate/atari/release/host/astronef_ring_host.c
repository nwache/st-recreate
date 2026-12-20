/* ai_return_to_astronefs (src/ai_tactics.c), cut out by atari/release/test_fixes_host.py, against stubs of the game
 * around it: each astronef's ring is RING_HEXES pairs (as unit_neighbour_hexes gives an astronef with all = 1), and
 * ai_choose_astronef_move only reports the list it is handed. Built with the stack protector: a write past the
 * frame's lists aborts the program.
 *
 * Prints, for the astronefs the current player owns (the argument: 4 or 0), "owned N: hexes H, graphs G": H the hex
 * list's length ai_choose_astronef_move saw (-1: no call), G the move graphs built. With 4 the original's 48-entry list
 * overflows (bug 7); with 0 the original tests a word nothing wrote (bug 17): the stack is painted first, so that
 * word is not the terminator. With "r": one astronef, the chooser finding a unit every round and its load refused (no
 * point spent): "refused: rounds N", N the boarding rounds -- for ever in the original (bug 16), stopped at
 * ROUNDS_CAP. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "machine.h"
#include "world_state.h"
#include "players.h"
#include "hex.h"
#include "misc.h"

#define RING_HEXES  15                           /* TURRETS_PER_ASTRONEF x (HEX_DIRECTIONS - 1) */
#define UNITS       64

uint8_t *unit_table;
int16_t player_astronef[MAX_PLAYERS + 1];
int16_t num_players, current_player, action_points;

#define ROUNDS_CAP  1000                         /* boarding rounds counted as "for ever" */

static uint8_t records[UNITS << UNIT_RECORD_SHIFT];
static int graphs, seen = -1, refusing, rounds;

void unit_neighbour_hexes(const uint8_t *unit, int16_t *out, int16_t all)
{
    (void)all;
    for (int16_t n = 0; n < RING_HEXES; n++) {
        *out++ = (int16_t)(unit[UNIT_COL] + n % 3);
        *out++ = (int16_t)(unit[UNIT_ROW] + n / 3);
    }
    *out = (int16_t)HEX_LIST_END;
}

void ai_build_move_graphs(void) { graphs++; }
void computer_view_update(void) {}
void ai_exec_board_astronef(struct ai_plan *plan) { (void)plan; }

int16_t ai_choose_astronef_move(struct ai_plan *plan, const int16_t *hexes, const int16_t *astronefs, int16_t mode)
{
    (void)plan, (void)astronefs, (void)mode;
    seen = 0;
    while (hexes[2 * seen] >= 0)
        seen++;
    if (refusing && ++rounds >= ROUNDS_CAP) {
        printf("refused: rounds %d (for ever)\n", rounds);
        exit(0);
    }
    return (int16_t)refusing;                    /* refusing: the same unit found each round, its load refused */
}

/* the stack below this frame painted with a non-terminator word, where the next call's locals will lie */
static int16_t painted;
static __attribute__((noinline)) void paint_stack(void)
{
    volatile int16_t paint[4096];
    for (int n = 0; n < 4096; n++)
        paint[n] = 0x0101;
    painted = paint[4095];
}

static void run(int16_t owned)
{
    memset(records, 0, sizeof records);
    unit_table = records;
    num_players = MAX_PLAYERS;
    current_player = 1;
    action_points = 5;
    for (int16_t p = 1; p <= MAX_PLAYERS; p++) {
        player_astronef[p] = (int16_t)(10 + p);
        uint8_t *astronef = unit_record_at(player_astronef[p]);
        astronef[UNIT_OWNER] = (uint8_t)(p <= owned ? current_player : 2);
        astronef[UNIT_COL] = (uint8_t)(4 * p), astronef[UNIT_ROW] = 5;
    }
    graphs = 0, seen = -1;
    paint_stack();
    ai_return_to_astronefs(0);
    printf("owned %d: hexes %d, graphs %d\n", owned, seen, graphs);
}

int main(int argc, char **argv)
{
    if (argc > 1 && argv[1][0] == 'r') {         /* bug 16: one astronef, a unit found each round, never boarded */
        refusing = 1;
        run(1);
        printf("refused: rounds %d\n", rounds);
        return 0;
    }
    run(argc > 1 ? (int16_t)(argv[1][0] - '0') : MAX_PLAYERS);   /* one run a process: an overflow stops it */
    return 0;
}
