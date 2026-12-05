/* The board view's C side (src/board_view.c). */
#ifndef FMP_BOARD_VIEW_H
#define FMP_BOARD_VIEW_H

#include <stdint.h>

#include "fmp.h"

#define DISSOLVE_X          FMP_ADDR(0x2af08u)   /* byte per step: the pixel's column in its 16x16 cell */
#define DISSOLVE_Y          FMP_ADDR(0x2b008u)   /* ...and its row */
#define DISSOLVE_CELL       16                   /* pixels a side */
#define DISSOLVE_STEPS      (DISSOLVE_CELL * DISSOLVE_CELL)
#define DISSOLVE_SWAPS      2000                 /* random transpositions shuffling the order */

#define MOUSE_X             FMP_ADDR(0x2a1acu)   /* word: the pointer, in screen pixels */
#define MOUSE_Y             FMP_ADDR(0x2a1aeu)
#define HEX_POINTER_OFFSET  15                   /* hex_screen_x/y + this = the hex's centre */
#define MINIMAP_FRAME_X     FMP_ADDR(0x2bad0u)   /* word: the minimap's view frame, its corner */
#define MINIMAP_FRAME_Y     FMP_ADDR(0x2bad2u)
#define MINIMAP_FRAME_W     FMP_ADDR(0x2bad4u)   /* word: ...and its size */
#define MINIMAP_FRAME_H     FMP_ADDR(0x2bad6u)
#define MINIMAP_TOP         8                    /* the grid's first row, pixels */
#define MINIMAP_ROW_PIXELS  5
#define MINIMAP_MAX_ROW     28
#define MINIMAP_LEFT_ODD    7                    /* an odd row's first column, pixels */
#define MINIMAP_LEFT_EVEN   10
#define MINIMAP_COL_PIXELS  6
#define MINIMAP_MAX_COL_ODD 14
#define MINIMAP_MAX_COL_EVEN 13

void init_dissolve_order(uint8_t *image);
void move_mouse_one_hex(uint8_t *image, int16_t key);                                  /* $1465C */
void minimap_click_to_view(uint8_t *image, int16_t x, int16_t y);                      /* $1C0D4 */                                              /* $14B3A */

#define DISSOLVE_ROWS_FULL  0xc0                 /* twelve full rows of cells, then the thirteenth cut at row 200 */
void dissolve_screen(uint8_t *image, uint32_t to, uint32_t from);                     /* $14BD8 */

#endif
