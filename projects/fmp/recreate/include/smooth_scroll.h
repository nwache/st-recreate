/* The release build's smooth scroll (src/smooth_scroll.c): a view's hex step shown as in-between frames, the whole
 * board sliding -- the terrain from the terrain buffer (include/map_buffer.h), the units and every board-relative mark
 * shifted (include/hex.h's view_shift), the panels and the pointer's things where they stand -- before the caller
 * draws the new view as it always has.
 *
 * WHICH BUILDS. The release build alone (not FMP_PINNED: the pinned builds keep the original's hex jump). On an STE
 * with the blitter free (on, and no PSG sample playing) two in-between frames, a third and two thirds of the step;
 * otherwise (an ST, the blitter off) none: the original's hex jump, the author's choice (src/smooth_scroll.c, THE
 * FRAMES). None either when the terrain buffer is not taken (too little memory). STATUS.md "The smooth scroll". */
#ifndef FMP_SMOOTH_SCROLL_H
#define FMP_SMOOTH_SCROLL_H

#include <stdint.h>

#ifndef FMP_PINNED
enum slide_layer { SLIDE_UNDER_UNITS, SLIDE_OVER_UNITS, SLIDE_ON_SCREEN };
/* a caller's own drawing in each in-between frame: under the units (a zone overlay), then over them (marks, panels);
 * drawing only, no state changed. The STE's playfield (include/playfield.h) asks for the board's marks over the units
 * and what stays put on the screen (SLIDE_ON_SCREEN) apart, in a pass of the game's own (its state changed as ever) */
typedef void slide_extras(void *context, enum slide_layer layer);

/* the in-between frames of the step from the view at (from_col, from_row) to (to_col, to_row), each one hex or none
 * on each axis (otherwise, a jump, nothing drawn); view_col and view_row are left as they were */
void smooth_scroll(int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row, slide_extras *extras, void *context);
/* the board's units and the caller's drawing under and over them, from the view at (col, row), every board position
 * moved by (shift_x, shift_y) and the hexes grown by grow_col / grow_row (include/hex.h's view shift and grow, put back
 * to 0 after): a slide's frame, and the STE playfield's picture (include/playfield.h) */
void draw_shifted_board(int16_t col, int16_t row, int16_t grow_col, int16_t grow_row, int16_t shift_x, int16_t shift_y,
                        slide_extras *extras, void *context);
#endif

#endif
