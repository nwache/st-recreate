/* End-of-game scores (src/scores.c): a unit is worth 1 point, an ore 2, aboard the player's astronefs. */
#ifndef FMP_SCORES_H
#define FMP_SCORES_H

#include <stdint.h>

#include "fmp.h"

#define GAME_OVER           FMP_ADDR(0x2ac14u)
#define ORE_ABOARD          FMP_ADDR(0x2aefau)   /* word per astronef slot: the ore its hold carries */
#define SCORE_UNITS         2                    /* a score row: +0 player, +2 units, +4 ore, +6 tie-break */
#define SCORE_ORE           4
#define SCORE_TIE           6

int16_t score_count_ore(uint8_t *image, int16_t owner);                                /* $25A4E */
uint32_t score_less(uint8_t *image, uint32_t a, uint32_t b);                           /* $25AAC */
#define SCORE_ROW_BYTES     8
void sort_scores(uint8_t *image, uint32_t rows);                                       /* $25B18 */
int16_t score_count_units(uint8_t *image, int16_t owner);                              /* $259CE */
#define SCORE_ROWS          FMP_ADDR(0x2bb20u)   /* 8-byte rows, row p for player p (row 0 unused) */
#define ASTRONEFS_OWNED     FMP_ADDR(0x2abfeu)   /* word per player */
void compute_scores(uint8_t *image);                                                   /* $25B7C */
#define SCORE_ROW_PLAYER    0                    /* a SCORE_ROWS row's words: the player, ... */
#define SCORE_ROW_UNITS     2
#define SCORE_ROW_ORE       4
#define SCORE_ROW_STEP      48                   /* draw_scores: the rows' spacing, centred on the middle row */
#define SCORES_MIDDLE_Y     100
void draw_scores(uint8_t *image);                                                      /* $25C04 */
#define RESET_MESSAGE       FMP_ADDR(0x25fcau)   /* "RESET YOUR COMPUTER", in TEXT */
#define HALT_PC             0x25fc4u             /* halt_reset_computer's `bra.s *`: the harness's stop for the end */
void halt_reset_computer(uint8_t *image);                                              /* $25F9E */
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
#define END_PICTURE         FMP_ADDR(0x25f88u)   /* "astrofin.spr", in TEXT */
#define WINS_SUFFIX         FMP_ADDR(0x25f95u)   /* " WINS !", in TEXT */
#define END_PICTURE_X       160                  /* the trophy sprite's x on the back screen */
#define WINNER_TEXT_BYTES   30                   /* end_of_game's frame buffer for "<name> WINS !" */
#define WINNER_TEXT_Y       120
void end_of_game(uint8_t *image);                                                      /* $25E88 */

#endif
