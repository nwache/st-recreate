/* board_view module helpers, verified against the original by test/test_catalog.py (gen_batch7.py). */
#include "machine.h"
#include "board_view.h"
#include "screen.h"
#include "hex.h"
#include "misc.h"
#include "gfx.h"
#include "text.h"

/* value limited to 0..high */
static int16_t clamp_to(int16_t value, int16_t high)
{
    return value > high ? high : value < 0 ? 0 : value;
}

static void swap_bytes(uint8_t *image, uint32_t a, uint32_t b)
{
    uint8_t kept = image[a];
    image[a] = image[b];
    image[b] = kept;
}

/* $14B3A: the 256 pixels of a 16x16 cell in order (x = step / 16, y = step % 16), then DISSOLVE_SWAPS random
 * transpositions (two random16 draws, low bytes) of both tables */
void init_dissolve_order(uint8_t *image)
{
    for (uint32_t step = 0; step < DISSOLVE_STEPS; step++) {
        image[DISSOLVE_X + step] = (uint8_t)(step / DISSOLVE_CELL);
        image[DISSOLVE_Y + step] = (uint8_t)(step % DISSOLVE_CELL);
    }
    for (int swap = 0; swap < DISSOLVE_SWAPS; swap++) {
        uint32_t a = random16(image) & 0xff;
        uint32_t b = random16(image) & 0xff;
        swap_bytes(image, DISSOLVE_X + a, DISSOLVE_X + b);
        swap_bytes(image, DISSOLVE_Y + a, DISSOLVE_Y + b);
    }
}

/* $1465C: keys 1-6 -- the mouse pointer moves to the centre of the neighbouring hex in direction 5 - key, when
 * that hex is on the board */
void move_mouse_one_hex(uint8_t *image, int16_t key)
{
    int16_t dir = (int16_t)(HEX_DIRECTIONS - 1 - key), col, row;
    hex_at_screen(image, (int16_t)be16(image + MOUSE_X), (int16_t)be16(image + MOUSE_Y), (int16_t)be16(image + VIEW_COL),
                  &col, &row);
    if (!(uint16_t)hex_step_on_board(image, col, row, dir))
        return;
    hex_neighbour(image, &col, &row, dir);
    wr16(image + MOUSE_X, (uint16_t)(hex_screen_x(image, col, row) + HEX_POINTER_OFFSET - be16(image + BOARD_SCROLL_X)));
    wr16(image + MOUSE_Y, (uint16_t)(hex_screen_y(image, col) + HEX_POINTER_OFFSET - be16(image + BOARD_SCROLL_Y)));
}

/* $1C0D4: a click at (x, y) on the minimap moves its view frame there: the click taken from the frame's centre,
 * then snapped to the minimap's grid -- rows of MINIMAP_ROW_PIXELS, columns of MINIMAP_COL_PIXELS from a margin
 * that depends on the row's parity -- and clamped to the board */
void minimap_click_to_view(uint8_t *image, int16_t x, int16_t y)
{
    x = (int16_t)(x - ((int16_t)be16(image + MINIMAP_FRAME_W) >> 1));
    y = (int16_t)(y - ((int16_t)be16(image + MINIMAP_FRAME_H) >> 1));
    int16_t row = clamp_to((int16_t)((int16_t)(y - MINIMAP_TOP) / MINIMAP_ROW_PIXELS), MINIMAP_MAX_ROW);
    wr16(image + MINIMAP_FRAME_Y, (uint16_t)(row * MINIMAP_ROW_PIXELS + MINIMAP_TOP));
    int16_t left = (row & 1) ? MINIMAP_LEFT_ODD : MINIMAP_LEFT_EVEN;
    int16_t col = clamp_to((int16_t)((int16_t)(x - left) / MINIMAP_COL_PIXELS), (row & 1) ? MINIMAP_MAX_COL_ODD : MINIMAP_MAX_COL_EVEN);
    wr16(image + MINIMAP_FRAME_X, (uint16_t)(col * MINIMAP_COL_PIXELS + left));
}

/* a pixel of `from` copied to `to`: get_pixel and plot_pixel work on the back screen, so it is pointed at each */
static void dissolve_pixel(uint8_t *image, uint32_t to, uint32_t from, int16_t x, int16_t y)
{
    wr32(image + SCREEN_BACK_PTR, from);
    int16_t colour = (int16_t)get_pixel(image, x, y);
    wr32(image + SCREEN_BACK_PTR, to);
    plot_pixel(image, x, y, colour);
}

/* $14BD8: `from` copied onto `to` pixel by pixel: 256 steps, each the same offset in every 16 x 16 cell (the
 * shuffled order), the last row of cells cut at row 200; the back screen pointer put back after */
void dissolve_screen(uint8_t *image, uint32_t to, uint32_t from)
{
    uint32_t back = be32(image + SCREEN_BACK_PTR);
    for (int16_t step = 0; step < DISSOLVE_STEPS; step++) {
        uint8_t dx = image[DISSOLVE_X + (uint32_t)step], dy = image[DISSOLVE_Y + (uint32_t)step];
        int16_t row = 0;
        for (; row < DISSOLVE_ROWS_FULL; row = (int16_t)(row + DISSOLVE_CELL))
            for (int16_t col = 0; col < SCREEN_PIXELS; col = (int16_t)(col + DISSOLVE_CELL))
                dissolve_pixel(image, to, from, (int16_t)(dx + col), (int16_t)(dy + row));
        for (int16_t col = 0; col < SCREEN_PIXELS; col = (int16_t)(col + DISSOLVE_CELL))
            if ((int16_t)(dy + row) < SCREEN_ROWS)
                dissolve_pixel(image, to, from, (int16_t)(dx + col), (int16_t)(dy + row));
    }
    wr32(image + SCREEN_BACK_PTR, back);
}
