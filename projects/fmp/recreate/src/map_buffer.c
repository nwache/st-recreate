/* The release build's terrain buffer (include/map_buffer.h).
 *
 * WORLD COORDINATES. A hex (col, row) has its 32x32 tile at x = 32 row - 16 (odd col) + 16, y = 24 col: the view from
 * (first_col, first_row) is the 320 x 200 window at x0 = 32 first_row + 16, y0 = 24 first_col + 8 (draw_terrain's
 * x = 32 (row - first_row) - 16 (odd col), y = 24 (col - first_col) - 8 seen from there).
 *
 * THE BUFFER is BUFFER_WIDTH x buffer_height pixels (BUFFER_HEIGHT; BUFFER_TALL_HEIGHT on an STE that glides, for its
 * pictures, when the largest free block leaves them and MEMORY_RESERVE beside it) holding a world rectangle (`held`) of at most that size, wrapping:
 * a world pixel lives at (x mod W, y mod H), so moving the rectangle never moves memory. A jump (or a new map) draws
 * the view alone; each move after it grows the rectangle by the strips the view reaches into, trimmed on the far side
 * once it would pass the buffer's size, and only those strips are drawn.
 *
 * A STRIP IS REBUILT, NOT PATCHED: every hex whose tile reaches into it drawn again, clipped to the strip, in
 * draw_terrain's order (column by column, row by row, each tile then the overlay). A pixel's value is its tiles' masked
 * writes in that order, so it comes out as a whole redraw would make it; pixels outside the strip were whole already
 * (a strip draws every tile that reaches it, wherever the tile's other part lies).
 *
 * AN AXIS THE VIEW STAYS INSIDE is narrowed to the view's when it moves, so a step draws strips no wider (or taller)
 * than the view: holding the margin across would double a vertical step's strip for a later sideways step's sake.
 *
 * THE WINDOW is copied to both the buffer the game redraws frames from (pak_screen_buffer) and the back screen in one
 * pass: draw_terrain's own copy between the two is skipped. A smooth scroll's in-between frame (map_buffer_slide) takes a window
 * anywhere between two views a step apart, the buffer first made to hold both, into the back screen alone: by the
 * blitter when free (at any pixel), else by the 68000 at whole groups (only the self-test's step ends: without the
 * blitter the game draws no frame between). STATUS.md "The terrain buffer" has the measurements. */
#include "map_buffer.h"

#ifndef FMP_PINNED
#include "machine.h"
#include "gfx.h"
#include "panels.h"
#include "fmp.h"
#include "world_state.h"
#include "sprites.h"
#include "text.h"
#include "tos.h"
#include "ste.h"
#include "playfield.h"

#define BUFFER_GROUPS       32
#define BUFFER_WIDTH        (BUFFER_GROUPS * PIXEL_GROUP)        /* 512: the view's 320 and three hexes each side */
#define BUFFER_ROW_BYTES    (BUFFER_GROUPS * GROUP_BYTES)
#define BUFFER_HEIGHT       256                  /* the view's 200 and more than a hex's 24 rows each side */
#define BUFFER_TALL_HEIGHT  512                  /* an STE gliding: its pictures' rows (include/playfield.h) */
_Static_assert((BUFFER_WIDTH & (BUFFER_WIDTH - 1)) == 0 && (BUFFER_HEIGHT & (BUFFER_HEIGHT - 1)) == 0
               && (BUFFER_TALL_HEIGHT & (BUFFER_TALL_HEIGHT - 1)) == 0,
               "powers of two: a world coordinate wraps by a mask, not a divide (a runtime call on the 68000)");
#define BUFFER_BYTES(rows)  ((uint32_t)BUFFER_ROW_BYTES * (rows))
#define VIEW_WIDTH          SCREEN_PIXELS
#define VIEW_HEIGHT         SCREEN_ROWS
#define TILE_SIDE           TILE_ROWS            /* a hex's tile: 32 x 32 */
#define TILE_GROUPS         2
#define MOVEM_BYTES         40                   /* copy_run's chunk: ten registers */
/* the free memory the buffer must leave: the game Mallocs during play too (a picture's PAK block, the file selector's
 * names, the pathfinder's maps), and a machine with less keeps the full redraw (a judgment, not a measurement) */
#define MEMORY_RESERVE      (128 * 1024uL)
#define WORLD_X0            VIEW_ODD_SHIFT       /* an even column's row 0 (an odd one's at 0), and the view's x0 past 32 first_row */
#define WORLD_Y0            (-VIEW_TOP_Y)        /* the view's y0 past 24 first_col */

static uint8_t *buffer;
static int16_t buffer_height = BUFFER_HEIGHT;   /* its rows: BUFFER_HEIGHT, or BUFFER_TALL_HEIGHT (take_buffer) */
static uint8_t no_memory, valid;
struct strip { int16_t x0, x1, y0, y1; };        /* a world rectangle, [x0, x1) x [y0, y1), x0 and x1 multiples of 16 */
static struct strip held;                        /* what the buffer holds, at most BUFFER_WIDTH x buffer_height */
static uint8_t built_bytes[BOARD_HEXES] __attribute__((aligned(2)));
static int16_t built_overlay;

/* a mod b, in 0 .. b - 1 for any a (b a power of two: two's complement makes the mask right for a negative a) */
static int16_t wrap(int16_t a, int16_t b)
{
    return (int16_t)(a & (b - 1));
}

/* floor(a / b) for b > 0 */
static int16_t floor_div(int16_t a, int16_t b)
{
    return (int16_t)(a >= 0 ? a / b : -((-a + b - 1) / b));
}

static int16_t max16(int16_t a, int16_t b) { return a > b ? a : b; }
static int16_t min16(int16_t a, int16_t b) { return a < b ? a : b; }

/* a x b: written as a 16 x 16 -> 32 product, so the 68000 gets a mulu.w rather than a call to __mulsi3 */
static uint32_t mul16(uint16_t a, uint16_t b)
{
    return (uint32_t)a * (uint32_t)b;
}

/* the buffer's bytes for the group at world (x, y) (x a multiple of 16) */
static uint8_t *at(int16_t x, int16_t y)
{
    return buffer + (uint16_t)wrap(y, buffer_height) * BUFFER_ROW_BYTES
           + (uint16_t)wrap(x, BUFFER_WIDTH) / PIXEL_GROUP * GROUP_BYTES;
}


/* `rows` rows of one group: from `source` (rows `source_step` apart) over `target` (the buffer's rows), each row's
 * two longs ANDed with the row's mask (`masks`, `mask_step` bytes apart) then ORed with the tile's, or with no
 * `masks` stored whole. On the 68000 a loop in asm (GCC's for the C took twice the cycles). */
static void put_rows(const uint8_t *source, uint16_t source_step, uint8_t *target, int16_t rows, const uint32_t *masks,
                     uint16_t mask_step)
{
#ifdef __m68k__
    uint32_t source_skip = source_step, mask_skip = mask_step;
    int16_t count = (int16_t)(rows - 1);
    if (masks)
        __asm__ volatile("1:\tmove.l (%2),%%d0\n\tmove.l (%1),%%d1\n\tand.l %%d0,%%d1\n\tor.l (%0),%%d1\n\t"
                         "move.l %%d1,(%1)\n\tand.l 4(%1),%%d0\n\tor.l 4(%0),%%d0\n\tmove.l %%d0,4(%1)\n\t"
                         "adda.l %4,%0\n\tadda.l %5,%2\n\tlea %c6(%1),%1\n\tdbf %3,1b"
                         : "+a"(source), "+a"(target), "+a"(masks), "+d"(count)
                         : "d"(source_skip), "d"(mask_skip), "i"(BUFFER_ROW_BYTES)
                         : "d0", "d1", "cc", "memory");
    else
        __asm__ volatile("1:\tmove.l (%0),(%1)\n\tmove.l 4(%0),4(%1)\n\tadda.l %3,%0\n\tlea %c4(%1),%1\n\tdbf %2,1b"
                         : "+a"(source), "+a"(target), "+d"(count)
                         : "d"(source_skip), "i"(BUFFER_ROW_BYTES)
                         : "cc", "memory");
#else
    /* elsewhere: the same stores, through the tile routines' portable group store */
    for (int16_t row = 0; row < rows; row++, source += source_step, target += BUFFER_ROW_BYTES)
        tile_group(target, source, masks ? *(const uint32_t *)((const uint8_t *)masks + mul16((uint16_t)row, mask_step)) : 0);
#endif
}

/* a tile column's rows row0..row1 (the column at `column`, rows `step` apart; `masks` the mask of its row
 * `mask_row`, rows `mask_step` apart, or 0 for rows stored whole) put at the buffer's byte `offset` in the rows from
 * world y + row0, split where they wrap */
static void put_band(const uint8_t *column, uint16_t step, uint16_t offset, int16_t y, int16_t row0, int16_t row1,
                     const uint32_t *masks, int16_t mask_row, uint16_t mask_step)
{
    while (row0 < row1) {
        int16_t top = wrap((int16_t)(y + row0), buffer_height);
        int16_t rows = min16((int16_t)(row1 - row0), (int16_t)(buffer_height - top));
        put_rows(column + mul16((uint16_t)row0, step), step, buffer + (uint16_t)top * BUFFER_ROW_BYTES + offset, rows,
                 masks ? (const uint32_t *)((const uint8_t *)masks + mul16((uint16_t)(row0 - mask_row), mask_step)) : 0, mask_step);
        row0 = (int16_t)(row0 + rows);
    }
}

/* the tile of entry `index` of `bank` (past its header), TILE_GROUPS or 1 group wide, at world (x, y), clipped to the
 * strip: a whole 32-pixel tile whose rows and groups do not wrap in the buffer (most) through draw_tile32_rows, the
 * screen's routine; otherwise its rows and groups inside the strip found once and each written through its masks */
static void put_tile(uint8_t *bank, int16_t index, int16_t x, int16_t y, int16_t groups, const struct strip *s)
{
    int16_t row0 = (int16_t)max16(0, (int16_t)(s->y0 - y)), row1 = (int16_t)min16(TILE_ROWS, (int16_t)(s->y1 - y));
    int16_t group0 = (int16_t)max16(0, (int16_t)((s->x0 - x) / PIXEL_GROUP));
    int16_t group1 = (int16_t)min16(groups, (int16_t)((s->x1 - x) / PIXEL_GROUP));
    if (row0 >= row1 || group0 >= group1)
        return;
    const uint8_t *source = bank_entry(bank, index) + TILE_HEADER_BYTES;
    int16_t straight = wrap(x, BUFFER_WIDTH) + groups * PIXEL_GROUP <= BUFFER_WIDTH;   /* the groups side by side */
    if (straight && groups == TILE_GROUPS && row0 == 0 && row1 == TILE_ROWS && group0 == 0 && group1 == groups
        && wrap(y, buffer_height) + TILE_ROWS <= buffer_height) {
        draw_tile32_rows(source, at(x, y), BUFFER_ROW_BYTES);
        return;
    }
    /* clipped (or wrapping): each group a column of rows row0..row1, in bands of one kind of mask */
    for (int16_t group = group0; group < group1; group++) {
        uint16_t offset = (uint16_t)wrap((int16_t)(x + group * PIXEL_GROUP), BUFFER_WIDTH) / PIXEL_GROUP * GROUP_BYTES;
        const uint8_t *column = source + group * GROUP_BYTES;
        uint16_t step = (uint16_t)(groups * GROUP_BYTES);
        if (groups == 1) {
            put_band(column, step, offset, y, row0, row1, &tile16_masks[0], 0, sizeof tile16_masks[0]);
            continue;
        }
        put_band(column, step, offset, y, row0, min16(row1, TILE32_MASKED_ROWS), &tile32_top_masks[0][group], 0,
                 sizeof tile32_top_masks[0]);
        put_band(column, step, offset, y, max16(row0, TILE32_MASKED_ROWS), min16(row1, TILE_ROWS - TILE32_MASKED_ROWS), 0, 0, 0);
        put_band(column, step, offset, y, max16(row0, TILE_ROWS - TILE32_MASKED_ROWS), row1, &tile32_bottom_masks[0][group],
                 TILE_ROWS - TILE32_MASKED_ROWS, sizeof tile32_bottom_masks[0]);
    }
}

/* every hex reaching into the strip drawn again, clipped to it, in draw_terrain's order. Not cleared first: the
 * tiles' masks leave no bit of a hex's pixels to what was under them (the full redraw's pixels inside the view do
 * not depend on the buffer's last contents: the self-test's "history" count, 0), so the strip's last contents never
 * show */
static void rebuild(int16_t x0, int16_t x1, int16_t y0, int16_t y1, const uint8_t *map)
{
    if (x0 >= x1 || y0 >= y1)
        return;
    const struct strip s = {x0, x1, y0, y1};
    int16_t first_col = floor_div((int16_t)(y0 - TILE_SIDE + 1 + VIEW_HEX_Y - 1), VIEW_HEX_Y);   /* tile reaches y0 */
    int16_t last_col = floor_div((int16_t)(y1 - 1), VIEW_HEX_Y);
    if (first_col < 0)
        first_col = 0;
    if (last_col > BOARD_COLS - 1)
        last_col = BOARD_COLS - 1;
    for (int16_t col = first_col; col <= last_col; col++) {
        int16_t shift = (int16_t)(WORLD_X0 - (col & 1 ? VIEW_ODD_SHIFT : 0));
        int16_t first_row = floor_div((int16_t)(x0 - shift - TILE_SIDE + 1 + VIEW_HEX_X - 1), VIEW_HEX_X);
        int16_t last_row = floor_div((int16_t)(x1 - 1 - shift), VIEW_HEX_X);
        if (first_row < 0)
            first_row = 0;
        if (last_row > BOARD_ROWS - 1)
            last_row = BOARD_ROWS - 1;
        for (int16_t row = first_row; row <= last_row; row++) {
            int16_t x = (int16_t)(row * VIEW_HEX_X + shift), y = (int16_t)(col * VIEW_HEX_Y);
            put_tile(terrain_tiles, map[board_index(col, row)], x, y, TILE_GROUPS, &s);
            if (hex_overlay_on)
                put_tile(hex_overlay_bank, 0, x, y, 1, &s);
        }
    }
}

/* the map's bytes (or the overlay) changed since the buffer was drawn: a tide's map switched in for another shows as
 * its bytes, so the pointer is not compared */
static int changed(const uint8_t *map)
{
    if (!valid || hex_overlay_on != built_overlay)
        return 1;
    if (!((uintptr_t)map & 1)) {                 /* even: a word at a time (a long would do no better on the 68000's bus) */
        for (uint16_t n = 0; n < BOARD_HEXES; n += 2)
            if (*(const uint16_t *)(map + n) != *(const uint16_t *)(built_bytes + n))
                return 1;
        return 0;
    }
    for (uint16_t n = 0; n < BOARD_HEXES; n++)
        if (map[n] != built_bytes[n])
            return 1;
    return 0;
}


/* the buffer holding the view alone, drawn whole */
static void hold_view_alone(const struct strip *view, const uint8_t *map)
{
    held = *view;
    rebuild(held.x0, held.x1, held.y0, held.y1, map);
}

/* `held` grown to take in `view` (the view's window, or a smooth scroll's two views together) -- trimmed on the side
 * the view moves away from when it would pass the buffer's size -- and only the part it gained drawn; drawn whole
 * (the view alone) when the map changed or the view lies too far for the two to meet */
static void cover(const uint8_t *map, const struct strip *at)
{
    const struct strip view = *at;
    if (changed(map)) {
        hold_view_alone(&view, map);
        built_overlay = hex_overlay_on;
        for (uint16_t n = 0; n < BOARD_HEXES; n++)
            built_bytes[n] = map[n];
        valid = 1;
        return;
    }
    int16_t inside_x = view.x0 >= held.x0 && view.x1 <= held.x1, inside_y = view.y0 >= held.y0 && view.y1 <= held.y1;
    if (inside_x && inside_y)
        return;                                  /* the view inside: nothing to draw */
    /* an axis the view stays inside is narrowed to the view's (the strips gained across it then no wider than the
     * view); along an axis it leaves, the held span grows */
    struct strip now = {inside_x ? view.x0 : min16(held.x0, view.x0), inside_x ? view.x1 : max16(held.x1, view.x1),
                        inside_y ? view.y0 : min16(held.y0, view.y0), inside_y ? view.y1 : max16(held.y1, view.y1)};
    if (now.x1 - now.x0 > BUFFER_WIDTH) {
        if (view.x1 > held.x1)
            now.x0 = (int16_t)(now.x1 - BUFFER_WIDTH);
        else
            now.x1 = (int16_t)(now.x0 + BUFFER_WIDTH);
    }
    if (now.y1 - now.y0 > buffer_height) {
        if (view.y1 > held.y1)
            now.y0 = (int16_t)(now.y1 - buffer_height);
        else
            now.y1 = (int16_t)(now.y0 + buffer_height);
    }
    const struct strip kept = {max16(now.x0, held.x0), min16(now.x1, held.x1), max16(now.y0, held.y0), min16(now.y1, held.y1)};
    if (kept.x0 >= kept.x1 || kept.y0 >= kept.y1) {   /* nothing in common: the view alone */
        hold_view_alone(&view, map);
        return;
    }
    rebuild(now.x0, kept.x0, now.y0, now.y1, map);   /* the columns gained, left and right, the whole height */
    rebuild(kept.x1, now.x1, now.y0, now.y1, map);
    rebuild(kept.x0, kept.x1, now.y0, kept.y0, map); /* the rows gained above and below, between them */
    rebuild(kept.x0, kept.x1, kept.y1, now.y1, map);
    held = now;
}

/* `bytes` (a multiple of 8) from `from` to both `to` and `also` (read once, written twice), or to `to` alone when
 * not `both` (a constant: each caller's loop its own). On the 68000 a movem of ten longs a chunk, then the last one to
 * four groups in one movem, in asm -- also because GCC 16.2 -Os made a plain C loop's two pointers one,
 * `move.l (a0)+,(a0,d0.l)`, whose destination the 68000 computes after the increment (4 bytes past the C's:
 * docs/gotchas.md). Elsewhere portable C. */
static inline __attribute__((always_inline)) void copy_run(const uint8_t *from, uint8_t *to, uint8_t *also, uint16_t bytes,
                                                           const int both)
{
#ifdef __m68k__
#define CHUNK_REGS "%%d0-%%d7/%%a2-%%a3"
#define CHUNK_CLOBBERS "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "a2", "a3", "memory"
#define TAIL_CLOBBERS "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "memory"
    if (both) {
        for (; bytes >= MOVEM_BYTES; bytes -= MOVEM_BYTES, to += MOVEM_BYTES, also += MOVEM_BYTES)
            __asm__ volatile("movem.l (%0)+," CHUNK_REGS "\n\tmovem.l " CHUNK_REGS ",(%1)\n\tmovem.l " CHUNK_REGS ",(%2)"
                             : "+a"(from) : "a"(to), "a"(also) : CHUNK_CLOBBERS);
    } else {
        for (; bytes >= MOVEM_BYTES; bytes -= MOVEM_BYTES, to += MOVEM_BYTES)
            __asm__ volatile("movem.l (%0)+," CHUNK_REGS "\n\tmovem.l " CHUNK_REGS ",(%1)" : "+a"(from) : "a"(to) : CHUNK_CLOBBERS);
    }
#define TAIL(regs) do {                                                                                                   \
        if (both)                                                                                                         \
            __asm__ volatile("movem.l (%0)," regs "\n\tmovem.l " regs ",(%1)\n\tmovem.l " regs ",(%2)"                  \
                             : : "a"(from), "a"(to), "a"(also) : TAIL_CLOBBERS);                                        \
        else                                                                                                              \
            __asm__ volatile("movem.l (%0)," regs "\n\tmovem.l " regs ",(%1)" : : "a"(from), "a"(to) : TAIL_CLOBBERS);  \
    } while (0)
    switch (bytes / GROUP_BYTES) {               /* the last one to four groups: one movem */
    case 1: TAIL("%%d0-%%d1"); break;
    case 2: TAIL("%%d0-%%d3"); break;
    case 3: TAIL("%%d0-%%d5"); break;
    case 4: TAIL("%%d0-%%d7"); break;
    }
#undef TAIL
#undef CHUNK_REGS
#undef CHUNK_CLOBBERS
#undef TAIL_CLOBBERS
#else
    for (uint16_t n = 0; n < bytes; n++) {
        to[n] = from[n];
        if (both)
            also[n] = from[n];
    }
#endif
}

#ifdef FMP_MAP_SELFTEST
static uint8_t original_only;                    /* the self-test's: map_buffer_view answers 0, draw_terrain draws */
#endif

/* a block of `bytes` when `largest` (the largest free block) leaves the reserve beside it, else 0 */
static uint8_t *alloc_leaving_reserve(int32_t largest, uint32_t bytes)
{
    if (largest < (int32_t)(bytes + MEMORY_RESERVE))
        return 0;
    return (uint8_t *)(uintptr_t)tos_malloc(bytes);
}

uint8_t *map_buffer_alloc(uint32_t bytes)
{
    return alloc_leaving_reserve(gemdos_malloc_largest(), bytes);
}

/* the buffer, once, when it leaves the game its reserve: 1 when there is one */
static int take_buffer(void)
{
#ifdef FMP_MAP_SELFTEST
    if (original_only)
        return 0;
#endif
    if (!buffer && !no_memory) {
        int32_t largest = gemdos_malloc_largest();
        buffer_height = BUFFER_HEIGHT;
#if defined(FMP_STE)
        /* an STE that glides (include/playfield.h): the taller buffer, when it leaves the pictures and the reserve */
        int32_t pictures = playfield_memory();
        if (pictures >= 0 && largest >= (int32_t)(BUFFER_BYTES(BUFFER_TALL_HEIGHT) + MEMORY_RESERVE) + pictures)
            buffer_height = BUFFER_TALL_HEIGHT;
#endif
        buffer = alloc_leaving_reserve(largest, BUFFER_BYTES(buffer_height));
        no_memory = buffer == 0;
    }
    return !no_memory;
}

/* the view from (first_col, first_row): its window's world corner */
static int16_t view_x0(int16_t first_row)
{
    return (int16_t)(first_row * VIEW_HEX_X + WORLD_X0);
}

static int16_t view_y0(int16_t first_col)
{
    return (int16_t)(first_col * VIEW_HEX_Y + WORLD_Y0);
}

/* the window at world (x0, y0), x0 a multiple of 16, to dst and also (or dst alone: not `both`, a constant): per
 * screen row, the buffer row's groups from x0's on, in two runs where the row wraps */
static inline __attribute__((always_inline)) void copy_window(int16_t x0, int16_t y0, uint8_t *dst, uint8_t *also, const int both)
{
    uint16_t from_group = (uint16_t)wrap(x0, BUFFER_WIDTH) / PIXEL_GROUP;
    uint16_t first_run = (uint16_t)(BUFFER_GROUPS - from_group) < VIEW_WIDTH / PIXEL_GROUP
                         ? (uint16_t)(BUFFER_GROUPS - from_group) : VIEW_WIDTH / PIXEL_GROUP;
    uint16_t first_bytes = (uint16_t)(first_run * GROUP_BYTES);
    for (int16_t y = 0; y < VIEW_HEIGHT; y++, dst += SCREEN_ROW_BYTES, also = both ? also + SCREEN_ROW_BYTES : also) {
        const uint8_t *row = buffer + (uint16_t)wrap((int16_t)(y0 + y), buffer_height) * BUFFER_ROW_BYTES;
        copy_run(row + from_group * GROUP_BYTES, dst, also, first_bytes, both);
        if (first_bytes < SCREEN_ROW_BYTES)
            copy_run(row, dst + first_bytes, both ? also + first_bytes : 0, (uint16_t)(SCREEN_ROW_BYTES - first_bytes), both);
    }
}

/* the window to both: a function of its own, its loop given every register (inlined beside cover's, it spilled) */
static __attribute__((noinline)) void copy_window_twice(int16_t x0, int16_t y0, uint8_t *dst, uint8_t *also)
{
    copy_window(x0, y0, dst, also, 1);
}

/* ...and to dst alone (a smooth scroll's frame without the blitter) */
static __attribute__((noinline)) void copy_window_once(int16_t x0, int16_t y0, uint8_t *dst)
{
    copy_window(x0, y0, dst, 0, 0);
}

int map_buffer_view(const uint8_t *map, int16_t first_col, int16_t first_row, uint8_t *dst, uint8_t *also)
{
    if (!take_buffer())
        return 0;
    int16_t x0 = view_x0(first_row), y0 = view_y0(first_col);
    const struct strip view = {x0, (int16_t)(x0 + VIEW_WIDTH), y0, (int16_t)(y0 + VIEW_HEIGHT)};
    cover(map, &view);
    copy_window_twice(x0, y0, dst, also);
    return 1;
}

int map_buffer_slide(const uint8_t *map, int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row, int16_t dx,
                     int16_t dy, uint8_t *dst)
{
    if (!take_buffer())
        return 0;
    int16_t from_x = view_x0(from_row), from_y = view_y0(from_col), to_x = view_x0(to_row), to_y = view_y0(to_col);
    const struct strip both = {min16(from_x, to_x), (int16_t)(max16(from_x, to_x) + VIEW_WIDTH), min16(from_y, to_y),
                               (int16_t)(max16(from_y, to_y) + VIEW_HEIGHT)};
    int16_t x0 = (int16_t)(from_x + dx), y0 = (int16_t)(from_y + dy), skew = wrap(x0, PIXEL_GROUP);
    if (x0 < both.x0 || x0 + VIEW_WIDTH > both.x1 || y0 < both.y0 || y0 + VIEW_HEIGHT > both.y1)
        return 0;                                /* not between the two views */
    if (skew && !STE_BLITTER_FREE())
        return 0;
    cover(map, &both);
    if (!STE_BLITTER_FREE()) {                   /* the 68000: whole groups */
        copy_window_once(x0, y0, dst);
        return 1;
    }
#ifdef FMP_STE
    /* the blitter (faster than the 68000 at the aligned window too), in one or two runs of rows (where the buffer's
     * rows wrap) */
    uint16_t from_group = (uint16_t)wrap(x0, BUFFER_WIDTH) / PIXEL_GROUP;
    for (int16_t y = 0; y < VIEW_HEIGHT;) {
        int16_t top = wrap((int16_t)(y0 + y), buffer_height);
        int16_t rows = min16((int16_t)(VIEW_HEIGHT - y), (int16_t)(buffer_height - top));
        const uint8_t *source = buffer + (uint16_t)top * BUFFER_ROW_BYTES;
        uint8_t *to = dst + mul16((uint16_t)y, SCREEN_ROW_BYTES);
#ifdef FMP_MAP_SELFTEST
        if (slide_window_in_c)                   /* the self-test's reference for the same window */
            ste_window_c(source, BUFFER_ROW_BYTES, BUFFER_GROUPS, from_group, (uint16_t)skew, (uint16_t)rows, to);
        else
#endif
        if (!ste_blit_window(source, BUFFER_ROW_BYTES, BUFFER_GROUPS, from_group, (uint16_t)skew, (uint16_t)rows, to))
            return 0;
        y = (int16_t)(y + rows);
    }
#ifdef FMP_MAP_SELFTEST
    slide_selftest_blits++;
#endif
    return 1;
#else
    return 0;                                    /* not reached: no blitter, no skew */
#endif
}

int16_t map_view_x(int16_t first_row)
{
    return view_x0(first_row);
}

int16_t map_view_y(int16_t first_col)
{
    return view_y0(first_col);
}

/* `rows` rows of `groups` groups from `from` (BUFFER_ROW_BYTES apart) to `to` (`stride` apart): the blitter, else the
 * 68000 */
static void copy_rect(const uint8_t *from, uint8_t *to, uint16_t stride, uint16_t groups, uint16_t rows)
{
#ifdef FMP_STE
    if (ste_blit_rect(from, BUFFER_ROW_BYTES, to, stride, groups, rows))
        return;
#endif
    for (; rows; rows--, from += BUFFER_ROW_BYTES, to += stride)
        copy_run(from, to, 0, (uint16_t)(groups * GROUP_BYTES), 0);
}

int map_buffer_picture(const uint8_t *map, int16_t x0, int16_t y0, uint16_t groups, uint16_t rows, uint8_t *dst,
                       uint16_t stride)
{
    if (!take_buffer() || groups * PIXEL_GROUP > BUFFER_WIDTH || rows > buffer_height || (x0 & (PIXEL_GROUP - 1)))
        return 0;
    const struct strip area = {x0, (int16_t)(x0 + groups * PIXEL_GROUP), y0, (int16_t)(y0 + rows)};
    cover(map, &area);
    uint16_t from_group = (uint16_t)wrap(x0, BUFFER_WIDTH) / PIXEL_GROUP;
    for (uint16_t y = 0; y < rows;) {            /* runs of rows and of groups, where the buffer wraps */
        int16_t top = wrap((int16_t)(y0 + y), buffer_height);
        uint16_t run_rows = (uint16_t)min16((int16_t)(rows - y), (int16_t)(buffer_height - top));
        const uint8_t *row = buffer + (uint16_t)top * BUFFER_ROW_BYTES;
        uint8_t *to = dst + (uint32_t)y * stride;
        for (uint16_t group = 0, from = from_group; group < groups; from = 0) {
            uint16_t run = (uint16_t)min16((int16_t)(groups - group), (int16_t)(BUFFER_GROUPS - from));
            copy_rect(row + from * GROUP_BYTES, to + group * GROUP_BYTES, stride, run, run_rows);
            group = (uint16_t)(group + run);
        }
        y = (uint16_t)(y + run_rows);
    }
    return 1;
}

void map_buffer_forget(void)
{
    valid = 0;
}

int16_t map_buffer_rows(void)
{
    return buffer ? buffer_height : 0;
}
#endif

#if !defined(FMP_PINNED) && defined(FMP_MAP_SELFTEST)
/* THE SELF-TEST (a test build only: release.py --map-selftest, run by game_main once the tiles and maps are loaded;
 * atari/release/scroll_check.py reads the answers and decides). Each view checked is drawn by draw_terrain's full
 * redraw twice -- over two different leftover buffers, which shows the pixels that depend on the buffer's last
 * contents (history) -- and by the terrain buffer, whose two copies (pak_screen_buffer, the back screen) must agree;
 * then the buffer's against the full redraw's, apart in the view's edge band (where the full redraw's clipped routine
 * differs on three tiles: include/map_buffer.h), whose differences are counted alone. The views: on each tide's map,
 * the overlay off then on, a random walk (hex steps, some jumps); then, the buffer kept, what changed() must catch:
 * the overlay switched, the tide's map switched, a map byte changed and put back. At each walk's end the buffer's
 * incremental view against a fresh one. Then the same walk timed both ways (200 Hz ticks). The buffer is freed at the
 * end: the game takes it (or not) at its own first view, after its own allocations. */
#include "screen.h"
#include "hex.h"

#define SELFTEST_SCREEN     (SCREEN_ROW_BYTES * SCREEN_ROWS)
#define WALK_STEPS          40
#define TIMED_STEPS         100
#define JUMP_EVERY          9                    /* steps: a jump to anywhere, the rest one hex */
#define SELFTEST_SEED       0x13579bdfu
#define POKED_COL           3                    /* the hex changed, from the view's corner */
#define POKED_ROW           4
#define SELFTEST_DONE       1                    /* map_selftest_done: finished ... */
#define SELFTEST_NO_MEMORY  2                    /* ... or not run: no memory for its screens */
/* the edge band: the top and bottom hex rows and the outer hex columns, drawn by the clipped routine in the full
 * redraw (colour 0 transparent where the tile routine has its fixed masks) */
#define EDGE_TOP            (VIEW_TOP_Y + TILE_ROWS)                          /* the first hex row's last line + 1 */
#define EDGE_BOTTOM         (VIEW_TOP_Y + (VIEW_COLUMNS - 1) * VIEW_HEX_Y)    /* the last hex row's first line */
#define EDGE_LEFT_BYTES     GROUP_BYTES          /* an odd row's cut half hex, each side */
#define EDGE_RIGHT_BYTES    (SCREEN_ROW_BYTES - GROUP_BYTES)

volatile uint32_t map_selftest_views, map_selftest_diff, map_selftest_history, map_selftest_incremental_diff;
volatile uint32_t map_selftest_edge_diff;        /* differences in the view's edge band, which the full redraw clips */
volatile uint32_t map_selftest_copies_diff;      /* the buffer's two copies apart */
volatile uint32_t map_selftest_ticks[2], map_selftest_done;   /* [0] the full redraw, [1] the buffer */
volatile uint32_t map_selftest_buffer_taken;     /* the buffer was Malloc'd (else every view was the full redraw's) */
volatile uint32_t map_selftest_buffer_rows;      /* ...and its rows (BUFFER_TALL_HEIGHT on an STE that glides) */
volatile uint16_t map_selftest_first[7];         /* the first difference: map, overlay, col, row, offset, full, buffer */
static uint32_t random_state;
static uint8_t *full_a, *full_b, *buffered;      /* the three drawings of a view */

static uint16_t next_random(void)
{
    random_state = random_state * 1103515245u + 12345u;
    return (uint16_t)(random_state >> 16);
}

/* the view drawn by draw_terrain into pak_screen_buffer, then kept in out; `full`: its own loop over a buffer of
 * `leftover` bytes, else the terrain buffer, its copy to the back screen compared with pak_screen_buffer */
static void draw(const uint8_t *map, int16_t col, int16_t row, uint8_t *out, int full, uint8_t leftover)
{
    if (full)
        for (uint16_t n = 0; n < SELFTEST_SCREEN; n++)
            pak_screen_buffer[n] = (uint8_t)(leftover ^ n);
    original_only = (uint8_t)full;
    draw_terrain(map, col, row, 1);
    original_only = 0;
    for (uint16_t n = 0; n < SELFTEST_SCREEN; n++) {
        out[n] = pak_screen_buffer[n];
        if (!full && screen_back[n] != pak_screen_buffer[n])
            map_selftest_copies_diff++;
    }
}

/* one view drawn the three ways and compared (`tag`: the map's number, kept with the first difference) */
static void check_view(const uint8_t *map, uint16_t tag, int16_t col, int16_t row)
{
    draw(map, col, row, full_a, 1, 0x00);
    draw(map, col, row, full_b, 1, 0xff);
    draw(map, col, row, buffered, 0, 0);
    for (uint16_t k = 0; k < SELFTEST_SCREEN; k++) {
        uint16_t line = k / SCREEN_ROW_BYTES, offset = k % SCREEN_ROW_BYTES;
        if (full_a[k] != full_b[k])
            map_selftest_history++;
        else if (buffered[k] == full_a[k])
            continue;
        else if (line < EDGE_TOP || line >= EDGE_BOTTOM || offset < EDGE_LEFT_BYTES || offset >= EDGE_RIGHT_BYTES)
            map_selftest_edge_diff++;
        else if (!map_selftest_diff++) {
            const uint16_t first[] = {tag, (uint16_t)hex_overlay_on, (uint16_t)col, (uint16_t)row, k, full_a[k], buffered[k]};
            for (unsigned f = 0; f < sizeof first / sizeof first[0]; f++)
                map_selftest_first[f] = first[f];
        }
    }
    map_selftest_views++;
}

/* the next view of a walk: a hex step most times, a jump now and then, inside the board's view origins */
static void step(int16_t *col, int16_t *row, int n)
{
    if (n % JUMP_EVERY == 0) {
        *col = (int16_t)(next_random() % (VIEW_MAX_COL + 1));
        *row = (int16_t)(next_random() % (VIEW_MAX_ROW + 1));
        return;
    }
    uint16_t way = next_random() % 4;
    int16_t c = (int16_t)(*col + (way == 0) - (way == 1)), r = (int16_t)(*row + (way == 2) - (way == 3));
    if (c >= 0 && c <= VIEW_MAX_COL)
        *col = c;
    if (r >= 0 && r <= VIEW_MAX_ROW)
        *row = r;
}

/* what changed() must see, the buffer kept from the view before: the overlay switched, the map switched, a byte of
 * the map changed (to the tile of the hex beside it, a tile that exists) and put back */
static void check_changes(uint8_t *map, const uint8_t *other_map, int16_t col, int16_t row)
{
    check_view(map, 0, col, row);
    hex_overlay_on = !hex_overlay_on;
    check_view(map, 0, col, row);
    hex_overlay_on = !hex_overlay_on;
    check_view(other_map, 1, col, row);
    uint8_t *poked = &map[board_index((int16_t)(col + POKED_COL), (int16_t)(row + POKED_ROW))];
    uint8_t kept = *poked;
    *poked = poked[1] != kept ? poked[1] : poked[-1];
    check_view(map, 0, col, row);
    *poked = kept;
    check_view(map, 0, col, row);
}

/* the buffer let go: the game decides on its own first view */
static void free_buffer(void)
{
    if (buffer)
        tos_mfree((uint32_t)(uintptr_t)buffer);
    buffer = 0;
    no_memory = 0;
    valid = 0;
}

void map_selftest(void)
{
    full_a = (uint8_t *)(uintptr_t)tos_malloc(SELFTEST_SCREEN);
    full_b = (uint8_t *)(uintptr_t)tos_malloc(SELFTEST_SCREEN);
    buffered = (uint8_t *)(uintptr_t)tos_malloc(SELFTEST_SCREEN);
    if (!full_a || !full_b || !buffered) {
        map_selftest_done = SELFTEST_NO_MEMORY;
        return;
    }
    const uint8_t *maps[] = {map_normal, map_low, map_high};
    int16_t overlay = hex_overlay_on;
    random_state = SELFTEST_SEED;
    int16_t col = 0, row = 0;
    for (unsigned m = 0; m < sizeof maps / sizeof maps[0]; m++)
        for (int16_t on = 0; on < 2; on++) {
            hex_overlay_on = on;
            map_buffer_forget();
            col = 0, row = 0;
            for (int n = 0; n < WALK_STEPS; n++) {
                step(&col, &row, n);
                check_view(maps[m], (uint16_t)m, col, row);
            }
            map_buffer_forget();                 /* the walk's last view drawn afresh against its incremental one */
            draw(maps[m], col, row, full_a, 0, 0);
            for (uint16_t k = 0; k < SELFTEST_SCREEN; k++)
                map_selftest_incremental_diff += full_a[k] != buffered[k];
        }
    check_changes(map_normal, map_low, col, row);
    map_selftest_buffer_taken = buffer != 0;
    map_selftest_buffer_rows = (uint32_t)map_buffer_rows();
    for (int full = 1; full >= 0; full--) {      /* the same walk, timed */
        random_state = SELFTEST_SEED;
        map_buffer_forget();
        col = 0, row = 0;
        uint32_t start = tos_hz_200();
        original_only = (uint8_t)full;
        for (int n = 0; n < TIMED_STEPS; n++) {
            step(&col, &row, n);
            draw_terrain(map_normal, col, row, 1);
        }
        original_only = 0;
        map_selftest_ticks[!full] = tos_hz_200() - start;
    }
    hex_overlay_on = overlay;
    free_buffer();
    tos_mfree((uint32_t)(uintptr_t)buffered);
    tos_mfree((uint32_t)(uintptr_t)full_b);
    tos_mfree((uint32_t)(uintptr_t)full_a);
    map_selftest_done = SELFTEST_DONE;
}
#endif
