/* Hex geometry (src/hex.c, src/game.c, src/board_setup.c). A hex is (col, row); the board is drawn turned,
 * a column running ACROSS the screen as a strip 32 px a hex and 24 px tall, odd columns 16 px left. */
#ifndef FMP_HEX_H
#define FMP_HEX_H

#include <stdint.h>

#include "fmp.h"
#include "cargo.h"                   /* HEX_OFF_BOARD */

#define HEX_PIXELS_ACROSS   32          /* one hex along a column strip */
#define HEX_ACROSS_SHIFT    5           /* log2(HEX_PIXELS_ACROSS) */
#define HEX_HALF_ACROSS     16          /* the middle of a hex along the strip */
#define HEX_PIXELS_DOWN     24          /* one column strip */
#define ODD_COLUMN_SHIFT    16          /* odd columns are drawn this far left */
#define STRIP_TOP_OFFSET    8           /* a strip's y starts this far above its column's band */
#define STRIP_SLANT_START   (HEX_PIXELS_DOWN - STRIP_TOP_OFFSET)   /* below this the next column's slant begins */
#define VIEW_MARGIN_COLS    4           /* center_view_on puts the hex this many columns from the edge */
#define VIEW_MARGIN_ROWS    5
#define VIEW_MAX_COL        28          /* the view's origin stays inside the board */
#define VIEW_MAX_ROW        13

int16_t hex_screen_x(uint8_t *image, int16_t col, int16_t row);                       /* $16932 */
int16_t hex_screen_y(uint8_t *image, int16_t col);                                    /* $1695C */
void center_view_on(uint8_t *image, int16_t col, int16_t row);                        /* $16972 */
int16_t hex_distance(uint8_t *image, int16_t col_a, int16_t row_a, int16_t col_b, int16_t row_b);  /* $16A22 */
void hex_at_screen(const uint8_t *image, int16_t x, int16_t y, int16_t strip_origin, int16_t *col_out,
                   int16_t *row_out);
void screen_to_hex(uint8_t *image, int16_t x, int16_t y, uint32_t col_out, uint32_t row_out,
                   int16_t strip_origin);                                             /* $16780 */
uint32_t vector_octant(uint8_t *image, int16_t dx, int16_t dy);                       /* $10214 */
uint32_t terrain_class(uint8_t *image, int16_t terrain);                              /* $1899A */
uint32_t hex_on_board(uint8_t *image, int16_t col, int16_t row);                      /* $18C9E */
uint32_t hexes_adjacent(uint8_t *image, int16_t col_a, int16_t row_a, int16_t col_b, int16_t row_b);  /* $16756 */
uint32_t hex_step_on_board(uint8_t *image, int16_t col, int16_t row, int16_t dir);     /* $1685A */

/* ---- one step to a neighbour: hex_step's three word tables, indexed by direction 0..5 ---- */
#define HEX_DIRECTIONS      6
#define HEX_STEP_ROWS_EVEN  FMP_ADDR(0x29082u)   /* row delta from an even column */
#define HEX_STEP_COLS       FMP_ADDR(0x2908eu)   /* column delta */
#define HEX_STEP_ROWS_ODD   FMP_ADDR(0x2909au)   /* row delta from an odd column */
#define HEX_LIST_END        0xffff               /* a hex list's terminating column */
#define NO_HEX              (-1)                 /* collect_neighbour_hexes: no hex to leave out */

/* the step in direction `dir` from a column of parity `odd`. The direction indexes the tables as the original's
 * `add.w d0,d0; move.w 0(a6,d0.w)`: a sign-extended word, so a stray direction reads before or after them. */
static inline void hex_step_deltas(const uint8_t *image, int odd, int16_t dir, uint16_t *col_delta, uint16_t *row_delta)
{
    uint32_t offset = (uint32_t)(int32_t)(int16_t)(dir * 2);
    *row_delta = be16(image + ((odd ? HEX_STEP_ROWS_ODD : HEX_STEP_ROWS_EVEN) + offset));
    *col_delta = be16(image + (HEX_STEP_COLS + offset));
}

/* (col, row) one step in direction `dir` */
static inline void hex_neighbour(const uint8_t *image, int16_t *col, int16_t *row, int16_t dir)
{
    uint16_t col_delta, row_delta;
    hex_step_deltas(image, *col & 1, dir, &col_delta, &row_delta);
    *row = (int16_t)(*row + row_delta);
    *col = (int16_t)(*col + col_delta);
}

void hex_step(uint8_t *image, uint32_t col_at, uint32_t row_at, int16_t dir);           /* $1682A */
int16_t hex_direction_to(uint8_t *image, int16_t col, int16_t row, int16_t to_col, int16_t to_row);  /* $169BE */
uint32_t hex_flags_clear(uint8_t *image, int16_t col, int16_t row, int16_t mask);     /* $16AA4 */
uint32_t collect_neighbour_hexes(uint8_t *image, int16_t col, int16_t row, int16_t skip_col, int16_t skip_row,
                                 uint32_t out);                                       /* $1119C */
uint32_t neighbour_list(uint8_t *image, int16_t col, int16_t row, uint32_t out);      /* $203D6 */
void unit_neighbour_hexes(uint8_t *image, uint32_t unit, uint32_t out, int16_t all);  /* $11212 */

#endif
