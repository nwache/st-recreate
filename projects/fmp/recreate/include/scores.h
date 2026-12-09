/* End-of-game scores (src/scores.c): a unit is worth 1 point, an ore 2, aboard the player's astronefs. */
#ifndef FMP_SCORES_H
#define FMP_SCORES_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"

#define GAME_OVER           FMP_ADDR(0x2ac14u)   /* game_over (world_state.h), for the image-model code */
#define ORE_ABOARD          FMP_ADDR(0x2aefau)   /* ore_aboard (world_state.h), likewise */
/* a score row's words: the player, its units, its ore, the tie-break (astronefs owned) */
enum { SCORE_PLAYER_WORD, SCORE_UNITS_WORD, SCORE_ORE_WORD, SCORE_TIE_WORD, SCORE_ROW_WORDS };
extern int16_t score_rows[MAX_PLAYERS + 1][SCORE_ROW_WORDS];   /* $2BB20: row p for player p (row 0 unused) */
#define ASTRONEFS_OWNED     FMP_ADDR(0x2abfeu)   /* player_astronefs_owned (world_state.h), for the image-model code */

int16_t score_count_ore(int16_t owner);                                                /* $25A4E */
uint32_t score_less(const int16_t *a, const int16_t *b);                               /* $25AAC */
void sort_scores(int16_t *rows);                                                       /* $25B18 */
int16_t score_count_units(int16_t owner);                                              /* $259CE */
void compute_scores(void);                                                             /* $25B7C */
#define SCORE_ROW_STEP      48                   /* draw_scores: the rows' spacing, centred on the middle row */
#define SCORES_MIDDLE_Y     100
void draw_scores(void);                                                                /* $25C04 */
#define HALT_PC             0x25fc4u             /* halt_reset_computer's `bra.s *`: the harness's stop for the end */
void halt_reset_computer(void);                                                        /* $25F9E */
/* On the host halt_reset_computer returns where the original hangs (and the harness stops it); a caller that would
 * carry on after it asks game_halted() and returns instead. A case's own stop (the kit's sched_stop_at, answered 1)
 * ends the run the same way: everything above it returns. run_ai_command clears the halt mark on entry. On target
 * halt_reset_computer never returns and no case stops, so it is always 0. */
#ifdef FMP_TARGET
#define game_halted()       0
#define clear_game_halted() ((void)0)
#else
#include "sched.h"
extern int g_game_halted;
#define game_halted()       (g_game_halted || g_case_stop_hits())
#define clear_game_halted() ((void)(g_game_halted = 0))
#endif
#define END_PICTURE_X       160                  /* the trophy sprite's x on the back screen */
#define WINNER_TEXT_BYTES   30                   /* end_of_game's local buffer for "<name> WINS !" */
#define WINNER_TEXT_Y       120
void end_of_game(void);                                                                /* $25E88 */

#endif
