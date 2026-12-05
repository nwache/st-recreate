/* Hex geometry, verified against the original by test/test_catalog.py (gen_hex.py). Word arithmetic
 * stays 16-bit like the original's. */
#include "machine.h"
#include "hex.h"

static int16_t view(const uint8_t *image, uint32_t global)
{
    return (int16_t)be16(image + global);
}

/* $16932 */
int16_t hex_screen_x(uint8_t *image, int16_t col, int16_t row)
{
    int16_t x = (int16_t)((int16_t)(row - view(image, VIEW_ROW)) * HEX_PIXELS_ACROSS);
    return (col & 1) ? (int16_t)(x - ODD_COLUMN_SHIFT) : x;
}

/* $1695C: muls.w, then the low word */
int16_t hex_screen_y(uint8_t *image, int16_t col)
{
    return (int16_t)((int16_t)(col - view(image, VIEW_COL)) * HEX_PIXELS_DOWN - STRIP_TOP_OFFSET);
}

static int16_t clamp(int16_t value, int16_t high)
{
    return value < 0 ? 0 : value > high ? high : value;
}

/* $16972 */
void center_view_on(uint8_t *image, int16_t col, int16_t row)
{
    wr16(image + VIEW_COL, (uint16_t)clamp((int16_t)(col - VIEW_MARGIN_COLS), VIEW_MAX_COL));
    wr16(image + VIEW_ROW, (uint16_t)clamp((int16_t)(row - VIEW_MARGIN_ROWS), VIEW_MAX_ROW));
}

/* $16A22. Moving `cols` columns also moves the row by up to half of them, rounded by which way the row
 * goes and the starting column's parity; the rest of the row difference costs a hex each. */
int16_t hex_distance(uint8_t *image, int16_t col_a, int16_t row_a, int16_t col_b, int16_t row_b)
{
    (void)image;
    int16_t cols = (int16_t)(col_b - col_a);
    if (cols < 0)
        cols = (int16_t)-cols;
    int16_t rows = (int16_t)(row_b - row_a);
    int16_t round_up = (int16_t)((int16_t)(cols + (cols & 1)) >> 1);   /* the sum wraps in a word first */
    int16_t round_down = (int16_t)(cols >> 1);
    int16_t absorbed;
    if (col_a & 1)
        absorbed = rows >= 0 ? round_down : round_up;
    else
        absorbed = rows >= 0 ? round_up : round_down;
    if (rows < 0)
        rows = (int16_t)-rows;
    return rows <= absorbed ? cols : (int16_t)(cols + rows - absorbed);
}

/* the hex under screen point (x, y). y picks the column strip (relative to strip_origin, which the callers pass as the view's
 * column), x the hex along it; inside the lower 8 px of a strip the slanted edge decides between this
 * column and the next. */
void hex_at_screen(const uint8_t *image, int16_t x, int16_t y, int16_t strip_origin, int16_t *col_out, int16_t *row_out)
{
    int16_t col = (int16_t)(y / HEX_PIXELS_DOWN + strip_origin);
    int16_t down = (int16_t)(y % HEX_PIXELS_DOWN);
    if (col & 1)
        x = (int16_t)(x + ODD_COLUMN_SHIFT);
    int16_t row = (int16_t)(x >> HEX_ACROSS_SHIFT);
    int16_t across = (int16_t)(x & (HEX_PIXELS_ACROSS - 1));
    if (down >= STRIP_SLANT_START) {
        if (across < HEX_HALF_ACROSS) {
            if (down > (int16_t)((across >> 1) + STRIP_SLANT_START)) {
                if (col & 1)
                    row--;
                col++;
            }
        } else if (down > (int16_t)(HEX_PIXELS_ACROSS - (across >> 1))) {
            if (!(col & 1))
                row++;
            col++;
        }
    }
    *col_out = (int16_t)(col - strip_origin + view(image, VIEW_COL));
    *row_out = (int16_t)(row + view(image, VIEW_ROW));
}

/* $16780: hex_at_screen's hex, stored at col_out / row_out */
void screen_to_hex(uint8_t *image, int16_t x, int16_t y, uint32_t col_out, uint32_t row_out, int16_t strip_origin)
{
    int16_t col, row;
    hex_at_screen(image, x, y, strip_origin, &col, &row);
    wr16(image + col_out, (uint16_t)col);
    wr16(image + row_out, (uint16_t)row);
}

/* $16756 */
uint32_t hexes_adjacent(uint8_t *image, int16_t col_a, int16_t row_a, int16_t col_b, int16_t row_b)
{
    return hex_distance(image, col_a, row_a, col_b, row_b) <= 1;
}

/* $1685A: is the neighbour in direction dir (0..5, compared unsigned) still on the board? Each direction
 * tests only the edges it can cross; an odd column's rows are one shorter at the bottom. */
uint32_t hex_step_on_board(uint8_t *image, int16_t col, int16_t row, int16_t dir)
{
    (void)image;
    int16_t odd = col & 1, last_col = BOARD_COLS - 1;
    switch ((uint16_t)dir) {
    case 0: return col >= 1 && row < odd + BOARD_ROWS - 2;
    case 1: return row < odd + BOARD_ROWS - 2;
    case 2: return col < last_col && row < BOARD_ROWS - 1;
    case 3: return col < last_col && row >= 1;
    case 4: return row > odd;
    case 5: return col >= 1 && row >= 1;
    default: return 0;
    }
}

/* $1682A (asm): *col_at, *row_at one step in direction `dir`: the parity read first, then the row word
 * updated, then the column word, each read-add-write like the original's `add.w d1,(a1)` / `add.w d1,(a0)` */
void hex_step(uint8_t *image, uint32_t col_at, uint32_t row_at, int16_t dir)
{
    uint16_t col_delta, row_delta;
    hex_step_deltas(image, image[col_at + 1] & 1, dir, &col_delta, &row_delta);
    wr16(image + row_at, (uint16_t)(be16(image + row_at) + row_delta));
    wr16(image + col_at, (uint16_t)(be16(image + col_at) + col_delta));
}

/* $169BE: the direction whose step from (col, row) lands on (to_col, to_row), else -1 */
int16_t hex_direction_to(uint8_t *image, int16_t col, int16_t row, int16_t to_col, int16_t to_row)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        int16_t step_col = col, step_row = row;
        hex_neighbour(image, &step_col, &step_row, dir);
        if (step_col == to_col && step_row == to_row)
            return dir;
    }
    return -1;
}

/* $16AA4 (asm): none of `mask`'s bits nor HEX_OFF_BOARD is set in the hex's flags. The offset is summed
 * in a word (`add.w`) and used sign-extended, as the original's */
uint32_t hex_flags_clear(uint8_t *image, int16_t col, int16_t row, int16_t mask)
{
    uint32_t offset = (uint32_t)(int32_t)(int16_t)(col * BOARD_ROWS * HEX_FLAG_BYTES + row * HEX_FLAG_BYTES);
    uint16_t flags = be16(image + (be32(image + HEX_FLAGS_PTR) + offset));
    return !(flags & (uint16_t)(mask | HEX_OFF_BOARD));
}
