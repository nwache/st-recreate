/* Hex geometry (src/hex.c, src/game.c, src/board_setup.c). A hex is (col, row); the board is drawn turned,
 * a column running ACROSS the screen as a strip 32 px a hex and 24 px tall, odd columns 16 px left. */
#ifndef FMP_HEX_H
#define FMP_HEX_H

#include <stdint.h>

#include "fmp.h"
#include "cargo.h"                   /* HEX_OFF_BOARD */
#include "world_state.h"             /* view_row, view_col, hex_flags, hex_step_table */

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

/* THE SMOOTH SCROLL'S IN-BETWEEN FRAMES (the release build's src/smooth_scroll.c) and the STE's playfield pictures
 * (src/playfield.c): the board drawn from a view, every board position moved by (view_shift_x, view_shift_y) pixels,
 * and the hexes drawn grown by view_grow_col columns and view_grow_row rows (negative: before the view's first, positive:
 * past its last; a slide's one hex, a playfield's up to two) toward the other windows shown; all 0 outside, and constant
 * 0 in the pinned builds (the original's drawing) */
#ifndef FMP_PINNED
extern int16_t view_shift_x, view_shift_y, view_grow_col, view_grow_row;
#define VIEW_SHIFT_X        view_shift_x
#define VIEW_SHIFT_Y        view_shift_y
#define VIEW_GROW_COL       view_grow_col
#define VIEW_GROW_ROW       view_grow_row
#else
#define VIEW_SHIFT_X        0
#define VIEW_SHIFT_Y        0
#define VIEW_GROW_COL       0
#define VIEW_GROW_ROW       0
#endif
/* a grow (-1, 0, 1) as a board loop takes it: the hexes it starts before the view's first (-1 or 0), and the hexes it
 * walks beyond the view's own (0 or 1). src/panels.c's view_span puts them together with the shift */
#define VIEW_GROW_BEFORE(grow)          ((grow) < 0 ? (grow) : 0)
#define VIEW_GROW_EXTRA(grow)           ((grow) < 0 ? -(grow) : (grow))

int16_t hex_screen_x(int16_t col, int16_t row);                                        /* $16932 */
int16_t hex_screen_y(int16_t col);                                                     /* $1695C */
void center_view_on(int16_t col, int16_t row);                                         /* $16972 */
int16_t hex_distance(int16_t col_a, int16_t row_a, int16_t col_b, int16_t row_b);      /* $16A22 */
void hex_at_screen(int16_t x, int16_t y, int16_t strip_origin, int16_t *col_out, int16_t *row_out);
void screen_to_hex(int16_t x, int16_t y, int16_t *col_out, int16_t *row_out, int16_t strip_origin);  /* $16780 */
uint32_t vector_octant(int16_t dx, int16_t dy);                                         /* $10214 */
#define TERRAIN_VALUES      126                  /* terrain bytes 0..125 (the table ends at cursor_off_sequence, $2905C) */
extern const uint8_t terrain_classes[TERRAIN_VALUES];   /* $28FDE: the class of each terrain value (board_setup.c) */
uint32_t terrain_class(int16_t terrain);                                               /* $1899A */
uint32_t hex_on_board(int16_t col, int16_t row);                                       /* $18C9E */
/* hex_on_board inlined, for the release's hex_step_on_board (six times a hex in a move graph): an odd column has no
 * row 0 and no last row, half hexes */
static inline uint32_t on_board(int16_t col, int16_t row)
{
    if (col < 0 || col >= BOARD_COLS)
        return 0;
    int16_t odd = col & 1;
    return row >= odd && row < BOARD_ROWS - odd;
}
uint32_t hexes_adjacent(int16_t col_a, int16_t row_a, int16_t col_b, int16_t row_b);   /* $16756 */
uint32_t hex_step_on_board(int16_t col, int16_t row, int16_t dir);                     /* $1685A */

/* ---- one step to a neighbour (hex_step_table, include/world_state.h) ---- */
#define HEX_LIST_END        0xffff               /* a hex list's terminating column */
#define NO_HEX              (-1)                 /* collect_neighbour_hexes: no hex to leave out */

/* the step in direction `dir` from a column of parity `odd`. The direction indexes the tables as the original's
 * `add.w d0,d0; move.w 0(a6,d0.w)`: a sign-extended word, so a stray direction reads the next table's words (every
 * caller passes 0..5: a loop over the directions, a facing, or a direction hex_step_on_board accepted) */
static inline void hex_step_deltas(int odd, int16_t dir, uint16_t *col_delta, uint16_t *row_delta)
{
    const int16_t *tables = &hex_step_table[0][0];
    *row_delta = (uint16_t)tables[(odd ? HEX_STEP_ROW_ODD : HEX_STEP_ROW_EVEN) * HEX_DIRECTIONS + dir];
    *col_delta = (uint16_t)tables[HEX_STEP_COL * HEX_DIRECTIONS + dir];
}

/* (col, row) one step in direction `dir` */
static inline void hex_neighbour(int16_t *col, int16_t *row, int16_t dir)
{
    uint16_t col_delta, row_delta;
    hex_step_deltas(*col & 1, dir, &col_delta, &row_delta);
    *row = (int16_t)(*row + row_delta);
    *col = (int16_t)(*col + col_delta);
}

void hex_step(int16_t *col, int16_t *row, int16_t dir);                                /* $1682A */
int16_t hex_direction_to(int16_t col, int16_t row, int16_t to_col, int16_t to_row);    /* $169BE */
uint32_t hex_flags_clear(int16_t col, int16_t row, int16_t mask);                      /* $16AA4 */
int16_t *collect_neighbour_hexes(int16_t col, int16_t row, int16_t skip_col, int16_t skip_row, int16_t *out);/* $1119C */
int16_t *neighbour_list(int16_t col, int16_t row, int16_t *out);                       /* $203D6 */
void unit_neighbour_hexes(const uint8_t *unit, int16_t *out, int16_t all);              /* $11212 */

#endif
