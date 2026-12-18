/* The release build's terrain buffer (src/map_buffer.c): the board's terrain kept drawn one hex and more around the
 * view, so a scroll step draws only the strip it uncovers instead of the view's 94 or 95 tiles.
 *
 * WHICH BUILDS. The release build alone (not FMP_PINNED): the pinned builds, which test_splice compares with the
 * original, keep draw_terrain's full redraw. C, its inner loops in 68000 asm each with a portable C twin (the twins
 * checked on a host against a straight redraw: STATUS.md "The terrain buffer").
 *
 * THE DIFFERENCE FROM THE ORIGINAL. The original draws the view's edge hexes, which the screen cuts, by the clipped
 * sprite routine (colour 0 transparent: what the hexes drawn before it left there shows through), the others by the
 * tile routine (fixed hex masks). In the buffer every hex is whole, so every one goes through the tile routine's
 * masks. The two agree on every pixel but for three of the 125 terrain tiles (17, 23, 89: 4 to 12 pixel bits each,
 * used on a few hexes of each tide's map); where such a hex sits on the view's edge, the original shows there the bits
 * of the hexes drawn before it, the buffer the tile's (never the last frame's: the full redraw's view does not depend
 * on its buffer's last contents, the self-test's "history"). STATUS.md "The terrain buffer" has the measurements. */
#ifndef FMP_MAP_BUFFER_H
#define FMP_MAP_BUFFER_H

#include <stdint.h>

#ifndef FMP_PINNED
/* the view from (first_col, first_row) of `map`'s terrain (and the hex overlay when hex_overlay_on), drawn into dst and
 * also (two 320 x 200 screens, written in one pass): 1 when the buffer did it, 0 when the caller must draw it (the
 * buffer not taken: too little memory free, src/map_buffer.c's MEMORY_RESERVE) */
int map_buffer_view(const uint8_t *map, int16_t first_col, int16_t first_row, uint8_t *dst, uint8_t *also);
void map_buffer_forget(void);                    /* the next view rebuilt in full */
/* a smooth scroll's in-between frame (src/smooth_scroll.c): the window (dx, dy) pixels from the view at (from_col,
 * from_row) toward the view at (to_col, to_row), a hex step away, into dst alone; the buffer made to hold both views.
 * 1 when done; 0 when the buffer is not taken, the window not between the two, or dx not a multiple of 16 and the
 * blitter not free (the 68000 copies whole groups: only the self-test's step ends, a frame between being the
 * blitter's alone) */
int map_buffer_slide(const uint8_t *map, int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row, int16_t dx,
                     int16_t dy, uint8_t *dst);

/* the view from (first_col, first_row): its window's world corner (the terrain buffer's coordinates) */
int16_t map_view_x(int16_t first_row);
int16_t map_view_y(int16_t first_col);
/* the STE's playfield (src/playfield.c): `rows` rows of `groups` groups of the terrain from world (x0, y0), x0 a
 * group's start, into dst (`stride` bytes a row); 1 when done, 0 when the buffer is not taken or the area larger */
int map_buffer_picture(const uint8_t *map, int16_t x0, int16_t y0, uint16_t groups, uint16_t rows, uint8_t *dst,
                       uint16_t stride);
/* a block of `bytes` when it leaves the game the buffer's reserve (MEMORY_RESERVE), else 0 */
uint8_t *map_buffer_alloc(uint32_t bytes);
/* the buffer's rows (0 before it is taken): 256, or 512 on an STE that glides (playfield_memory: its pictures are
 * up to 296 rows tall) when the largest free block leaves the taller buffer, the pictures and the reserve */
int16_t map_buffer_rows(void);

#ifdef FMP_MAP_SELFTEST
void map_selftest(void);                         /* the test build's comparison with the full redraw (game_main) */
void slide_selftest(void);                       /* ...and the smooth scroll's frames' (src/smooth_scroll.c) */
extern volatile uint32_t slide_selftest_blits;   /* ...map_buffer_slide's windows by the blitter */
extern uint8_t slide_window_in_c;                /* ...set: map_buffer_slide's blitter windows drawn by ste_window_c */
#endif
#endif

#endif
