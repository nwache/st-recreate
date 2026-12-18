/* board_view module: the dissolve between screens, the key-driven pointer step and the minimap's view frame, verified
 * against the original on the target (make test; gen_batch7.py and the view batches). Native (batch 140): the dissolve
 * order and the minimap frame are defined here, pinned (include/fmp_at.h). */
#include "machine.h"
#include "fmp_at.h"
#include "board_view.h"
#include "screen.h"
#include "hex.h"
#include "ikbd.h"
#include "misc.h"
#include "gfx.h"
#include "text.h"
#include "tos.h"

FMP_AT(0x2af08) uint8_t dissolve_x[DISSOLVE_STEPS];
FMP_AT(0x2b008) uint8_t dissolve_y[DISSOLVE_STEPS];
FMP_AT(0x2bad0) int16_t minimap_frame_x;
FMP_AT(0x2bad2) int16_t minimap_frame_y;
FMP_AT(0x2bad4) int16_t minimap_frame_w;
FMP_AT(0x2bad6) int16_t minimap_frame_h;

/* value limited to 0..high */
static int16_t clamp_to(int16_t value, int16_t high)
{
    return value > high ? high : value < 0 ? 0 : value;
}

static void swap_bytes(uint8_t *a, uint8_t *b)
{
    uint8_t kept = *a;
    *a = *b;
    *b = kept;
}

/* $14B3A: the 256 pixels of a 16x16 cell in order (x = step / 16, y = step % 16), then DISSOLVE_SWAPS random
 * transpositions (two random16 draws, low bytes) of both tables */
void init_dissolve_order(void)
{
    for (uint32_t step = 0; step < DISSOLVE_STEPS; step++) {
        dissolve_x[step] = (uint8_t)(step / DISSOLVE_CELL);
        dissolve_y[step] = (uint8_t)(step % DISSOLVE_CELL);
    }
    for (int swap = 0; swap < DISSOLVE_SWAPS; swap++) {
        uint32_t a = random16() & 0xff;
        uint32_t b = random16() & 0xff;
        swap_bytes(&dissolve_x[a], &dissolve_x[b]);
        swap_bytes(&dissolve_y[a], &dissolve_y[b]);
    }
}

/* $1465C: keys 1-6 -- the mouse pointer moves to the centre of the neighbouring hex in direction 5 - key, when that hex
 * is on the board */
void move_mouse_one_hex(int16_t key)
{
    int16_t dir = (int16_t)(HEX_DIRECTIONS - 1 - key), col, row;
    hex_at_screen(mouse_x, mouse_y, view_col, &col, &row);
    if (!(uint16_t)hex_step_on_board(col, row, dir))
        return;
    hex_neighbour(&col, &row, dir);
    mouse_x = (int16_t)(hex_screen_x(col, row) + HEX_POINTER_OFFSET - board_scroll_x);
    mouse_y = (int16_t)(hex_screen_y(col) + HEX_POINTER_OFFSET - board_scroll_y);
}

/* $1C0D4: a click at (x, y) on the minimap moves its view frame there: the click taken from the frame's centre, then
 * snapped to the minimap's grid -- rows of MINIMAP_ROW_PIXELS, columns of MINIMAP_COL_PIXELS from a margin that depends
 * on the row's parity -- and clamped to the board */
void minimap_click_to_view(int16_t x, int16_t y)
{
    x = (int16_t)(x - (minimap_frame_w >> 1));
    y = (int16_t)(y - (minimap_frame_h >> 1));
    int16_t row = clamp_to((int16_t)((int16_t)(y - MINIMAP_TOP) / MINIMAP_ROW_PIXELS), MINIMAP_MAX_ROW);
    minimap_frame_y = (int16_t)(row * MINIMAP_ROW_PIXELS + MINIMAP_TOP);
    int16_t left = (row & 1) ? MINIMAP_LEFT_ODD : MINIMAP_LEFT_EVEN;
    int16_t col = clamp_to((int16_t)((int16_t)(x - left) / MINIMAP_COL_PIXELS), (row & 1) ? MINIMAP_MAX_COL_ODD : MINIMAP_MAX_COL_EVEN);
    minimap_frame_x = (int16_t)(col * MINIMAP_COL_PIXELS + left);
}

#ifdef FMP_PINNED
/* a pixel of `from` copied to `to`: get_pixel and plot_pixel work on the back screen, so it is pointed at each */
static void dissolve_pixel(uint8_t *to, uint8_t *from, int16_t x, int16_t y)
{
    screen_back = from;
    int16_t colour = (int16_t)get_pixel(x, y);
    screen_back = to;
    plot_pixel(x, y, colour);
}

#define DISSOLVE_START               0
#define PACE_DISSOLVE(start, step)   ((void)(start), (void)(step))
#else
/* THE RELEASE BUILD'S DISSOLVE keeps the original's pace instead of its code's. The original's takes 427 VBLs on an
 * STE, 439 on an ST (Hatari, the tide's banner): its C's get_pixel and plot_pixel, ending just before the tide's sound.
 * The release's own get_pixel and plot_pixel took 765 to 807 VBLs, the board still dissolving well after the sound.
 * So the pixel's four plane bits are copied at once (what get_pixel then plot_pixel leave), and each of the 256 steps
 * waits for its share of DISSOLVE_VBLS on TOS's VBL count. Not on the 200 Hz clock (the game's timer_ticks, TOS's
 * _hz_200: both Timer C's): paced on it, 1,730 ticks took 519 VBLs in Hatari, the clock a sixth slow under the sound.
 * Measured so: 432 VBLs on the STE, 456 on the ST (where the sample's interrupt leaves the copies less time), each
 * ending just before its sound, as the original's. */
#define DISSOLVE_VBLS       433                  /* the original's, between its STE's and its ST's */

static void dissolve_pixel(uint8_t *to, uint8_t *from, int16_t x, int16_t y)
{
    uint32_t offset = (uint32_t)(uint16_t)y * SCREEN_ROW_BYTES + (((uint16_t)x >> 1) & ~(GROUP_BYTES - 1));
    uint16_t bit = pixel_bits[x & (PIXEL_GROUP - 1)];
    for (uint32_t plane = 0; plane < PLANES * 2; plane += 2) {
        uint8_t *word = to + offset + plane;
        wr16(word, (uint16_t)((be16(word) & ~bit) | (be16(from + offset + plane) & bit)));
    }
}

static int32_t frclock_sv(void)
{
    return (int32_t)be32(LOW_MEMORY + FRCLOCK);
}

/* TOS's VBL count (supervisor) */
static uint32_t frclock(void)
{
    return (uint32_t)tos_supexec((uint32_t)(uintptr_t)frclock_sv);
}

/* the dissolve's `step` not before its share of DISSOLVE_VBLS since `start` */
static void pace_dissolve(uint32_t start, int16_t step)
{
    uint32_t due = (uint32_t)step * DISSOLVE_VBLS / DISSOLVE_STEPS;
    while (frclock() - start < due)
        ;
}
#define DISSOLVE_START               frclock()
#define PACE_DISSOLVE(start, step)   pace_dissolve(start, step)
#endif

/* $14BD8: `from` copied onto `to` pixel by pixel: 256 steps, each the same offset in every 16 x 16 cell (the shuffled
 * order), the last row of cells cut at row 200; the back screen pointer put back after. In the release build each
 * step keeps the original's pace (PACE_DISSOLVE) */
void dissolve_screen(uint8_t *to, uint8_t *from)
{
    uint8_t *back = screen_back;
    uint32_t start = DISSOLVE_START;
    for (int16_t step = 0; step < DISSOLVE_STEPS; step++) {
        PACE_DISSOLVE(start, step);
        uint8_t dx = dissolve_x[step], dy = dissolve_y[step];
        int16_t row = 0;
        for (; row < DISSOLVE_ROWS_FULL; row = (int16_t)(row + DISSOLVE_CELL))
            for (int16_t col = 0; col < SCREEN_PIXELS; col = (int16_t)(col + DISSOLVE_CELL))
                dissolve_pixel(to, from, (int16_t)(dx + col), (int16_t)(dy + row));
        for (int16_t col = 0; col < SCREEN_PIXELS; col = (int16_t)(col + DISSOLVE_CELL))
            if ((int16_t)(dy + row) < SCREEN_ROWS)
                dissolve_pixel(to, from, (int16_t)(dx + col), (int16_t)(dy + row));
    }
    screen_back = back;
}
