/* The release build's STE hardware scroll (src/playfield.c): while the board's view glides from one hex view to the
 * next, the screen shows a PLAYFIELD picture -- larger than the screen, the board drawn over every window the glide
 * passes -- through the STE video's fine scroll (its screen address to the word, its pixel shift, its line width),
 * which the VBL moves GLIDE_X pixels across or GLIDE_Y rows down every frame: nothing copied to move. The game's pass
 * draws the next picture meanwhile, two hexes ahead, at its own pace.
 *
 * WHICH BUILDS AND MACHINES. The release build with FMP_STE, on an STE (the _MCH cookie: ste_present's STE_VIDEO) with
 * the blitter in use (the terrain's copies into a picture); otherwise the view jumps or slides as before
 * (include/smooth_scroll.h). The pinned builds have none of it.
 *
 * WHEN. Only while the display is behind the view: the pass that steps the view draws a picture covering both, the
 * passes between draw nothing new; once the display has caught up the next pass draws the usual screens, and the
 * playfield ends at that swap. Whatever else draws (a dialog, a message) does so on the usual screens, as before.
 *
 * WHAT IS IN A PICTURE. The terrain (the terrain buffer's, include/map_buffer.h), the units and the caller's board
 * marks, placed through include/hex.h's view shift and grow. What stays put on the screen (the panels, the carried
 * unit) is hidden while the board glides: the caller changes its state without drawing it, and the usual screens
 * bring it back when the glide ends. The pointer stays. STATUS.md "The STE's hardware scroll". */
#ifndef FMP_PLAYFIELD_H
#define FMP_PLAYFIELD_H

#include <stdint.h>

#if !defined(FMP_PINNED) && defined(FMP_STE)
#include "smooth_scroll.h"

/* the pass's drawing in the playfield: the step from the view at (from_col, from_row) to view_col / view_row (or none:
 * the glide going on), `draw` called under the units (SLIDE_UNDER_UNITS: a zone overlay), for the board marks over
 * them (SLIDE_OVER_UNITS) and for the screen's own drawing (SLIDE_ON_SCREEN), then the picture shown (a view too far
 * to glide to shown at once). With no step, the picture shown already going to the view and the marks not
 * `marks_moving` (a shot, the target marks' bob, the path changed), nothing is drawn: SLIDE_ON_SCREEN's state alone,
 * then a VBL waited. 1 when done so (the caller skips its own drawing and swap); 0 when the pass draws as before (no
 * glide going on and no step, the display caught up, or the machine without) */
int playfield_pass(int16_t from_col, int16_t from_row, int marks_moving, slide_extras *draw, void *context);
/* 1 while the display is further from the view than two hexes: the edge scroll's next step waits */
int playfield_behind(void);
/* the edge scroll's step (scroll_rows, scroll_cols: a hex) made two hexes while the machine glides, where the view
 * stays on the board: the pass then has two hexes' glide to draw the next picture in */
void playfield_stride(int16_t *rows, int16_t *cols);
/* the edge scroll's step (edge_scroll's result `moved`, scroll_rows / scroll_cols) as the glide takes it: none while
 * the display is too far behind (playfield_behind: the step waits), two hexes while gliding (playfield_stride; the
 * pass that ends the turn, timer_event set, draws as usual). The step's `moved` returned (0 when it waits) */
int16_t playfield_edge_step(int16_t moved);
/* a key or a click (last_key, mouse_buttons) while the board glides: the usual screens drawn with the view -- the
 * terrain, `draw`'s SLIDE_UNDER_UNITS, the units, its SLIDE_OVER_UNITS (drawing only, as a slide's frame) -- and
 * swapped, which ends the playfield: the input then acts on the board shown */
void playfield_settle_on_input(slide_extras *draw, void *context);
/* the pictures' bytes still to take on a machine that glides (0 once taken; -1 on a machine that does not glide, or
 * when they could not be had): the terrain buffer takes its taller rows only when it leaves them (map_buffer_rows) */
int32_t playfield_memory(void);
void playfield_reset_sv(void);                   /* the STE's video as TOS has it, at the program's end (supervisor) */
void playfield_vbl(void);                        /* the glide, from the VBL (mouse_cursor_vbl), first */
void playfield_off_sv(void);                     /* (supervisor) the screens swapped as usual: the playfield ends */
int playfield_gliding(void);                     /* a picture shown or about to be */
/* the display's offset from the view (view_col, view_row) on screen: what the pointer is over is the view's board
 * point (x + dx, y + dy) while the display lags behind it */
void playfield_lag(int16_t *dx, int16_t *dy);
/* the cursor's screen and row stride: the window's first byte in the picture shown, or the front screen */
uint8_t *playfield_cursor_screen(uint8_t *front);
uint16_t playfield_cursor_stride(void);
int16_t playfield_cursor_dx(void);               /* ...and the pixels its x is drawn further right (the pixel shift) */
#endif

#endif
