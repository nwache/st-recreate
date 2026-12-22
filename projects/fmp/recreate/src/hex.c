/* Hex geometry, verified against the original on the target (make test; gen_hex.py, gen_batch82.py). Native (batch
 * 129): the view's origin, the hex flags and the step tables are the world state's (include/world_state.h). Word
 * arithmetic stays 16-bit like the original's. */
#include "hex.h"

#ifndef FMP_PINNED
int16_t view_shift_x, view_shift_y, view_grow_col, view_grow_row;   /* a smooth scroll's frame (include/hex.h) */
#endif

/* $16932 */
int16_t hex_screen_x(int16_t col, int16_t row)
{
    int16_t x = (int16_t)((int16_t)(row - view_row) * HEX_PIXELS_ACROSS + VIEW_SHIFT_X);
    return (col & 1) ? (int16_t)(x - ODD_COLUMN_SHIFT) : x;
}

/* $1695C: muls.w, then the low word */
int16_t hex_screen_y(int16_t col)
{
    return (int16_t)((int16_t)(col - view_col) * HEX_PIXELS_DOWN - STRIP_TOP_OFFSET + VIEW_SHIFT_Y);
}

static int16_t clamp(int16_t value, int16_t high)
{
    return value < 0 ? 0 : value > high ? high : value;
}

/* $16972 */
void center_view_on(int16_t col, int16_t row)
{
    view_col = clamp((int16_t)(col - VIEW_MARGIN_COLS), VIEW_MAX_COL);
    view_row = clamp((int16_t)(row - VIEW_MARGIN_ROWS), VIEW_MAX_ROW);
}

/* $16A22. Moving `cols` columns also moves the row by up to half of them, rounded by which way the row
 * goes and the starting column's parity; the rest of the row difference costs a hex each. */
int16_t hex_distance(int16_t col_a, int16_t row_a, int16_t col_b, int16_t row_b)
{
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
void hex_at_screen(int16_t x, int16_t y, int16_t strip_origin, int16_t *col_out, int16_t *row_out)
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
    *col_out = (int16_t)(col - strip_origin + view_col);
    *row_out = (int16_t)(row + view_row);
}

/* $16780: hex_at_screen's hex, stored at col_out / row_out */
void screen_to_hex(int16_t x, int16_t y, int16_t *col_out, int16_t *row_out, int16_t strip_origin)
{
    hex_at_screen(x, y, strip_origin, col_out, row_out);
}

/* $16756 */
uint32_t hexes_adjacent(int16_t col_a, int16_t row_a, int16_t col_b, int16_t row_b)
{
    return hex_distance(col_a, row_a, col_b, row_b) <= 1;
}

/* $1685A: is the neighbour in direction dir (0..5, compared unsigned) still on the board? The pinned builds keep the
 * original's per-direction edges, wrong at the bottom: direction 1 takes the parity the wrong way round, refusing
 * (even column, row 22) -> row 23, a real hex, and letting (odd, 22) -> (odd, 23) through; direction 2 lets (even, 22),
 * and directions 3 and 5 (even, 23), step onto an odd column's row 23 (hex_on_board: an odd column has no row 0 and no
 * row 23, half hexes). The release (STATUS.md, "Known bugs fixed", F) asks hex_on_board of the neighbour itself. */
uint32_t hex_step_on_board(int16_t col, int16_t row, int16_t dir)
{
#ifndef FMP_PINNED
    if ((uint16_t)dir >= HEX_DIRECTIONS)
        return 0;
    hex_neighbour(&col, &row, dir);
    return hex_on_board(col, row);
#else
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
#endif
}

/* $1682A (asm): *col, *row one step in direction `dir`: the parity read first, then the row word updated, then the
 * column word, each read-add-write like the original's `add.w d1,(a1)` / `add.w d1,(a0)` (the order counts when the
 * two pointers overlap) */
void hex_step(int16_t *col, int16_t *row, int16_t dir)
{
    uint16_t col_delta, row_delta;
    hex_step_deltas(*col & 1, dir, &col_delta, &row_delta);
    *row = (int16_t)(*row + row_delta);
    *col = (int16_t)(*col + col_delta);
}

/* $169BE: the direction whose step from (col, row) lands on (to_col, to_row), else -1 */
int16_t hex_direction_to(int16_t col, int16_t row, int16_t to_col, int16_t to_row)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        int16_t step_col = col, step_row = row;
        hex_neighbour(&step_col, &step_row, dir);
        if (step_col == to_col && step_row == to_row)
            return dir;
    }
    return -1;
}

/* $16AA4 (asm): none of `mask`'s bits nor HEX_OFF_BOARD is set in the hex's flags. The byte offset is summed in a
 * word (`add.w`) and used sign-extended, as the original's */
uint32_t hex_flags_clear(int16_t col, int16_t row, int16_t mask)
{
    int16_t offset = (int16_t)(col * BOARD_ROWS * HEX_FLAG_BYTES + row * HEX_FLAG_BYTES);
    uint16_t flags = *(const uint16_t *)((const uint8_t *)hex_flags + offset);
    return !(flags & (uint16_t)(mask | HEX_OFF_BOARD));
}
