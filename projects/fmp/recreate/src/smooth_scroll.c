/* The release build's smooth scroll (include/smooth_scroll.h).
 *
 * A FRAME is the old view's board shifted part of the way to the new one: the terrain buffer's window that far
 * along (map_buffer_slide, into the back screen alone), the caller's under-units drawing, the units of the old view
 * grown by the hex column and row the new one brings in, the caller's over-units drawing, then the screens swapped.
 * Every board position goes through hex_screen_x / hex_screen_y or the two unit / zone loops, which add the shift
 * (include/hex.h); the panels and what follows the pointer are drawn where they stand.
 *
 * THE FRAMES: SLIDE_FRAMES steps a hex, the last of them the caller's own drawing of the new view: 11 then 21 pixels
 * across, 8 then 16 rows down. Without the blitter the window moves by whole groups across (a 16-pixel multiple,
 * rounded toward the old view) and a frame equal to the one before (or to the old view) is left out: a step across
 * has one in-between frame (16 pixels), a step down two. */
#include "smooth_scroll.h"

#ifndef FMP_PINNED
#include "map_buffer.h"
#include "hex.h"
#include "panels.h"
#include "screen.h"
#include "gfx.h"
#include "ste.h"
#include "world_state.h"

/* a hex step: two in-between frames, then the new view. Three (8 pixels a frame) cost too much: an in-between frame
 * takes about three VBLs (the window 22 to 28 ms, the units 12, then the swap's wait), and a step became slower than
 * the original's full redraw (STATUS.md "The smooth scroll") */
#define SLIDE_FRAMES        3

/* frame `frame` of SLIDE_FRAMES' share of `span` pixels, `step` (-1, 0, 1) its way, to the nearest pixel (11 and 21
 * of a step's 32 across, 8 and 16 of its 24 down) */
static int16_t share(int16_t step, int16_t span, int16_t frame)
{
    int16_t pixels = (int16_t)((span * frame * 2 + SLIDE_FRAMES) / (2 * SLIDE_FRAMES));
    return (int16_t)(step * pixels);
}

/* -1, 0 or 1: the step on one axis */
static int16_t unit_step(int16_t from, int16_t to)
{
    return from < to ? 1 : from > to ? -1 : 0;
}

/* dx rounded toward 0 to whole groups (the window's x without the blitter) */
static int16_t whole_groups(int16_t dx)
{
    return dx < 0 ? (int16_t)-((-dx) & ~(PIXEL_GROUP - 1)) : (int16_t)(dx & ~(PIXEL_GROUP - 1));
}

/* one frame into the back screen, (dx, dy) pixels from the view at (from_col, from_row) toward (to_col, to_row), a
 * step of (step_col, step_row): 1 when drawn, 0 when the terrain buffer could not (map_buffer_slide). view_col and
 * view_row are the from view's while it draws */
static int draw_frame(int16_t from_col, int16_t from_row, int16_t step_col, int16_t step_row, int16_t dx, int16_t dy,
                      slide_extras *extras, void *context)
{
    if (!map_buffer_slide(map_current, from_col, from_row, (int16_t)(from_col + step_col), (int16_t)(from_row + step_row), dx, dy,
                          screen_back))
        return 0;
    draw_shifted_board(from_col, from_row, step_col, step_row, (int16_t)-dx, (int16_t)-dy, extras, context);
    return 1;
}

void draw_shifted_board(int16_t col, int16_t row, int16_t grow_col, int16_t grow_row, int16_t shift_x, int16_t shift_y,
                        slide_extras *extras, void *context)
{
    view_grow_col = grow_col;
    view_grow_row = grow_row;
    view_shift_x = shift_x;
    view_shift_y = shift_y;
    if (extras)
        extras(context, SLIDE_UNDER_UNITS);
    draw_board_units(col, row);
    if (extras)
        extras(context, SLIDE_OVER_UNITS);
    view_shift_x = view_shift_y = view_grow_col = view_grow_row = 0;
}

void smooth_scroll(int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row, slide_extras *extras, void *context)
{
    int16_t step_col = unit_step(from_col, to_col), step_row = unit_step(from_row, to_row);
    if ((!step_col && !step_row) || from_col + step_col != to_col || from_row + step_row != to_row)
        return;                                  /* no step, or a jump */
    int16_t kept_col = view_col, kept_row = view_row;
    view_col = from_col;
    view_row = from_row;
    int16_t last_dx = 0, last_dy = 0;
    for (int16_t frame = 1; frame < SLIDE_FRAMES; frame++) {
        int16_t dx = share(step_row, VIEW_HEX_X, frame), dy = share(step_col, VIEW_HEX_Y, frame);
        if (!STE_BLITTER_FREE())
            dx = whole_groups(dx);
        if (dx == last_dx && dy == last_dy)
            continue;
        last_dx = dx, last_dy = dy;
        if (!draw_frame(from_col, from_row, step_col, step_row, dx, dy, extras, context))
            break;
        swap_screens();
    }
    view_col = kept_col;
    view_row = kept_row;
}
#endif

#if !defined(FMP_PINNED) && defined(FMP_MAP_SELFTEST)
/* THE SELF-TEST (a test build only: release.py --map-selftest; game_main runs it once a saved game's board is set up,
 * atari/release/scroll_check.py reads the answers). From a few views, every step of the eight that stays on the board,
 * the zone overlay (a test pattern) drawn on every other:
 * - THE ENDS: a frame shifted by the whole step must be the new view's plain drawing byte for byte (the old view's own
 *   hexes then lie wholly off the screen), an unshifted one the old view's (the new view's hexes off it);
 * - THE FRAMES BETWEEN: smooth_scroll run as the game runs it, its callback recording each frame's offset (and the
 *   offsets of one step across and one down kept for the script to check); then each such frame drawn again from the
 *   other side -- from the new view, stepping back -- must match byte for byte: the same world window, the same hexes
 *   in the same order (each side grown toward the other), the units, the zones and the test's hex numbers (drawn
 *   through hex_screen_x / hex_screen_y, which carry the shift) placed by two different views' arithmetic; and with
 *   the blitter, each drawn once more with the window by ste_window_c (the C the blitter's is checked against) --
 *   the other end's frame takes the same window, so only this pins the skew and group the blitter is given.
 * Then a walk of steps timed with the slide and without (200 Hz ticks). */
#include "tos.h"
#include "text.h"

#define TEST_SCREEN         (SCREEN_ROW_BYTES * SCREEN_ROWS)
#define TEST_ZONE_EVERY     7                    /* the test zone pattern: every seventh hex (prime to BOARD_ROWS) */
#define TEST_MARK_EVERY     5                    /* the test hex numbers: every fifth hex ... */
#define TEST_MARK_NUMBER    37                   /* ... showing this (two digits) */
#define TEST_MARK_INK       15
#define TEST_MARK_PAPER     1
#define WALK_STEPS_EACH     10                   /* the timed walk: ten steps each way of five (across, back, down, back,
                                                  * diagonal) */
#define RECORD_VIEW         2                    /* views[]'s entry whose step across and step down are kept */
#define RECORD_LONGS        (1 + 2 * (SLIDE_FRAMES - 1))   /* a kept step: its frame count, then each frame's dx, dy */
volatile uint32_t slide_selftest_cases, slide_selftest_pairs, slide_selftest_diff, slide_selftest_first[6];
volatile uint32_t slide_selftest_offsets[2][RECORD_LONGS];  /* [0] the step across (row + 1), [1] down (col + 1) */
volatile uint32_t slide_selftest_blits;          /* map_buffer_slide's windows by the blitter */
volatile uint32_t slide_selftest_references;     /* frames between drawn again with the window in C, and compared */
uint8_t slide_window_in_c;                       /* set: map_buffer_slide's blitter windows drawn by ste_window_c */
volatile uint32_t slide_selftest_ticks[2];       /* the timed walk: [0] without the slide, [1] with */
volatile uint32_t slide_selftest_done;           /* 1 finished, 2 not run (no memory for its screens) */
static uint8_t test_zones[BOARD_HEXES];

/* the test's drawing in a frame: the zones under the units when asked; over them a hex number on a pattern of hexes
 * (each placed by hex_screen_x / hex_screen_y); and while `recording`, the frame's offset kept */
struct test_frame {
    int zones, recording;
    int16_t frames, dx[SLIDE_FRAMES], dy[SLIDE_FRAMES];
};

static void test_extras(void *context, enum slide_layer layer)
{
    struct test_frame *frame = context;
    if (layer == SLIDE_UNDER_UNITS) {
        if (frame->zones)
            draw_zone_overlay(view_col, view_row);
        return;
    }
    if (frame->recording && frame->frames < SLIDE_FRAMES) {
        frame->dx[frame->frames] = (int16_t)-view_shift_x;
        frame->dy[frame->frames] = (int16_t)-view_shift_y;
        frame->frames++;
    }
    text_opaque = (int16_t)TEXT_OPAQUE_ON;
    set_text_colours(TEST_MARK_INK, TEST_MARK_PAPER);
    for (int16_t col = (int16_t)(view_col - 1); col <= view_col + VIEW_COLUMNS; col++)
        for (int16_t row = (int16_t)(view_row - 1); row <= view_row + VIEW_ROWS_EVEN + 1; row++)
            if (col >= 0 && col < BOARD_COLS && row >= 0 && row < BOARD_ROWS && board_index(col, row) % TEST_MARK_EVERY == 0)
                draw_hex_number(TEST_MARK_NUMBER, col, row);
}

/* the zone overlay under the units, as human_deploy draws it (the ends' frames: no numbers, as the plain views) */
static void zones_under(void *context, enum slide_layer layer)
{
    (void)context;
    if (layer == SLIDE_UNDER_UNITS)
        draw_zone_overlay(view_col, view_row);
}

/* the view at (col, row) drawn the plain way (the zones under the units when `zones`), kept in out */
static void plain_view(int16_t col, int16_t row, int zones, uint8_t *out)
{
    view_col = col;
    view_row = row;
    draw_terrain(map_current, col, row, 1);
    if (zones)
        draw_zone_overlay(col, row);
    draw_board_units(col, row);
    for (uint16_t n = 0; n < TEST_SCREEN; n++)
        out[n] = screen_back[n];
}

/* the back screen against `expected`, the first difference kept: the view, the step, `kind` (0 the unshifted end,
 * 1 the whole step, 2 a frame between against the other end, 3 against the window in C) with its offset, the byte */
static void compare(int16_t col, int16_t row, int16_t step_col, int16_t step_row, uint32_t kind, int16_t dx, int16_t dy,
                    const uint8_t *expected)
{
    for (uint16_t n = 0; n < TEST_SCREEN; n++)
        if (screen_back[n] != expected[n] && !slide_selftest_diff++) {
            const uint32_t first[] = {(uint32_t)col, (uint32_t)row, (uint32_t)(step_col + 1) << 4 | (uint32_t)(step_row + 1),
                                      kind | (uint32_t)(uint8_t)dx << 8 | (uint32_t)(uint8_t)dy << 16, n,
                                      (uint32_t)screen_back[n] << 8 | expected[n]};
            for (unsigned f = 0; f < sizeof first / sizeof first[0]; f++)
                slide_selftest_first[f] = first[f];
        }
}

/* a step's end: the frame from (col, row) at `whole` (the full step) or none, against `expected` */
static void check_end(int16_t col, int16_t row, int16_t step_col, int16_t step_row, int whole, int zones, const uint8_t *expected)
{
    view_col = col;
    view_row = row;
    int16_t dx = (int16_t)(whole ? step_row * VIEW_HEX_X : 0), dy = (int16_t)(whole ? step_col * VIEW_HEX_Y : 0);
    if (!draw_frame(col, row, step_col, step_row, dx, dy, zones ? zones_under : 0, 0))
        return;                                  /* not counted: the case count tells */
    slide_selftest_cases++;
    compare(col, row, step_col, step_row, (uint32_t)whole, dx, dy, expected);
}

/* a frame between: (dx, dy) from (col, row) toward the step, against the same frame from the step's other end */
static void check_between(int16_t col, int16_t row, int16_t step_col, int16_t step_row, int16_t dx, int16_t dy, int zones,
                          uint8_t *kept)
{
    struct test_frame frame = {.zones = zones};
    view_col = col;
    view_row = row;
    if (!draw_frame(col, row, step_col, step_row, dx, dy, test_extras, &frame))
        return;
    for (uint16_t n = 0; n < TEST_SCREEN; n++)
        kept[n] = screen_back[n];
    if (STE_BLITTER_FREE()) {                    /* the blitter's window against the same in C (an absolute check: the
                                                  * other end's frame takes the same window) */
        slide_window_in_c = 1;
        int drawn = draw_frame(col, row, step_col, step_row, dx, dy, test_extras, &frame);
        slide_window_in_c = 0;
        if (drawn) {
            slide_selftest_references++;
            compare(col, row, step_col, step_row, 3, dx, dy, kept);
        }
    }
    int16_t to_col = (int16_t)(col + step_col), to_row = (int16_t)(row + step_row);
    view_col = to_col;
    view_row = to_row;
    if (!draw_frame(to_col, to_row, (int16_t)-step_col, (int16_t)-step_row, (int16_t)(dx - step_row * VIEW_HEX_X),
                    (int16_t)(dy - step_col * VIEW_HEX_Y), test_extras, &frame))
        return;
    slide_selftest_pairs++;
    compare(col, row, step_col, step_row, 2, dx, dy, kept);
}

void slide_selftest(void)
{
    static const int16_t views[][2] = {{0, 0}, {1, 1}, {7, 4}, {14, 6}, {27, 12}, {VIEW_MAX_COL, VIEW_MAX_ROW}};
    uint8_t *old_view = (uint8_t *)(uintptr_t)tos_malloc(TEST_SCREEN);
    uint8_t *new_view = (uint8_t *)(uintptr_t)tos_malloc(TEST_SCREEN);
    if (!old_view || !new_view) {
        slide_selftest_done = 2;
        return;
    }
    uint8_t *zones_kept = zone_overlay_map;
    for (uint16_t n = 0; n < BOARD_HEXES; n++)
        test_zones[n] = (uint8_t)(n % TEST_ZONE_EVERY == 0);
    zone_overlay_map = test_zones;
    int16_t col_kept = view_col, row_kept = view_row, zones = 0;
    for (unsigned v = 0; v < sizeof views / sizeof views[0]; v++)
        for (int16_t step_col = -1; step_col <= 1; step_col++)
            for (int16_t step_row = -1; step_row <= 1; step_row++) {
                int16_t col = views[v][0], row = views[v][1], to_col = (int16_t)(col + step_col), to_row = (int16_t)(row + step_row);
                if ((!step_col && !step_row) || to_col < 0 || to_col > VIEW_MAX_COL || to_row < 0 || to_row > VIEW_MAX_ROW)
                    continue;
                zones ^= 1;
                plain_view(col, row, zones, old_view);
                plain_view(to_col, to_row, zones, new_view);
                check_end(col, row, step_col, step_row, 1, zones, new_view);
                check_end(col, row, step_col, step_row, 0, zones, old_view);
                struct test_frame frames = {.zones = zones, .recording = 1};
                view_col = col;
                view_row = row;
                smooth_scroll(col, row, to_col, to_row, test_extras, &frames);
                for (int16_t f = 0; f < frames.frames; f++)
                    check_between(col, row, step_col, step_row, frames.dx[f], frames.dy[f], zones, old_view);
                int kept = v == RECORD_VIEW && ((!step_col && step_row == 1) || (step_col == 1 && !step_row));
                if (kept) {
                    volatile uint32_t *record = slide_selftest_offsets[step_col];
                    record[0] = (uint32_t)frames.frames;
                    for (int16_t f = 0; f < frames.frames && f < SLIDE_FRAMES - 1; f++) {
                        record[1 + 2 * f] = (uint32_t)frames.dx[f];
                        record[2 + 2 * f] = (uint32_t)frames.dy[f];
                    }
                }
            }
    zone_overlay_map = zones_kept;
    static const int8_t walk[][2] = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}, {1, 1}};   /* (col, row) steps, each WALK_STEPS_EACH */
    for (int slide = 0; slide < 2; slide++) {
        int16_t col = 4, row = 0;
        uint32_t start = tos_hz_200();
        for (unsigned w = 0; w < sizeof walk / sizeof walk[0]; w++)
            for (int n = 0; n < WALK_STEPS_EACH; n++) {
                int16_t to_col = (int16_t)(col + walk[w][0]), to_row = (int16_t)(row + walk[w][1]);
                if (slide)
                    smooth_scroll(col, row, to_col, to_row, 0, 0);
                col = to_col, row = to_row;
                view_col = col, view_row = row;
                draw_terrain(map_current, col, row, 1);
                draw_board_units(col, row);
                swap_screens();
            }
        slide_selftest_ticks[slide] = tos_hz_200() - start;
    }
    view_col = col_kept;
    view_row = row_kept;
    tos_mfree((uint32_t)(uintptr_t)new_view);
    tos_mfree((uint32_t)(uintptr_t)old_view);
    slide_selftest_done = 1;
}
#endif
