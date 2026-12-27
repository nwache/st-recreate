/* The release build's STE hardware scroll (include/playfield.h), its panels hidden while the board glides.
 *
 * THE PICTURES. Two, PF_STRIDE bytes a row (PF_GROUPS groups, 464 pixels) and PF_ROWS rows (296), one shown while the
 * pass draws the other. A picture holds every window between the display's position when the pass began (and the view
 * it was gliding to) and the pass's view: x0 a group's start, the columns to the last window's right edge, the rows to
 * its bottom. While the board glides the edge scroll steps STEP_HEXES hexes at a time (playfield_stride), and only once
 * the display is within LEAD_HEXES of the view, so a picture holds at most SPAN_HEXES beyond the screen (a view further
 * away -- a jump -- is shown at once, no glide). No more margin is needed: between the step's test and the pass the
 * display only moves toward the view. The glide needs the terrain buffer's taller rows (map_buffer_rows: taken only
 * when memory allows; else the view slides as on the ST).
 *
 * THE PACE. A pass takes 4 to 10 VBLs (the new strips of terrain, the picture's copy, the units: up, with the hex
 * borders, the most), and draws two hexes' way: the display glides them in 12.8 VBLs across, 12 down, so it reaches
 * the next picture before it runs out of the last one, and glides on without a stop. A step of one hex a pass (as at
 * first) left the display waiting for each picture, 2 to 4 still frames a hex. A pass with nothing new to draw (the
 * display not yet near enough to step again, no shot, target mark or path changing) draws nothing and waits a VBL.
 *
 * THE GLIDE. Each VBL moves the display's world position (at_x, at_y) GLIDE_X pixels across and GLIDE_Y rows down
 * toward the shown picture's view, then points the STE video at the window: the screen address at the window's first
 * group and row, its pixel shift (HSCROLL) the window's pixels past that group, the line width the picture's extra
 * words a row (four fewer with a pixel shift: the video then reads a group more). The video counter is written as well
 * as the base, so the frame about to be displayed starts there. That is all the VBL does: a few register writes, in the
 * vertical blank (playfield_vbl runs first in the cursor's VBL routine).
 *
 * THE PANELS are not drawn while the board glides: a picture holds the board alone (the terrain, the units, the board's
 * marks). The pass's own drawing of what stays put on the screen (the panels, the carried unit) is skipped, its state
 * changed as ever (the pointer hidden or shown, the mode). The pointer stays: drawn by the cursor's VBL routine at the
 * window (playfield_cursor_*). When the glide ends, the usual screens come back with the panels.
 *
 * THE END. When the display has reached the view and no step is pending, the pass draws the usual screens; their swap
 * (swap_screens_trap5, through playfield_off_sv) asks the VBL to put the usual display back: the line width and pixel
 * shift 0, the screen address the new front screen's. */
#include "playfield.h"

#if !defined(FMP_PINNED) && defined(FMP_STE)
#include "machine.h"
#include "cursor.h"
#include "gfx.h"
#include "hex.h"
#include "ikbd.h"
#include "map_buffer.h"
#include "misc.h"
#include "panels.h"
#include "screen.h"
#include "ste.h"
#include "text.h"
#include "tos.h"
#include "world_state.h"

#define STEP_HEXES          2                    /* the edge scroll's step while gliding: a pass draws two hexes' way */
#define LEAD_HEXES          2                    /* the next step waits until the display is this close to the view */
#define LEAD_X              (LEAD_HEXES * VIEW_HEX_X)
#define LEAD_Y              (LEAD_HEXES * VIEW_HEX_Y)
#define SPAN_HEXES          (LEAD_HEXES + STEP_HEXES)   /* a picture's windows: the display's to the view's */
/* a picture's row: the screen's 320 pixels and SPAN_HEXES hexes, both ends rounded out to a group (464) ... */
#define PF_GROUPS           ((SCREEN_PIXELS + SPAN_HEXES * VIEW_HEX_X + 2 * (PIXEL_GROUP - 1)) / PIXEL_GROUP)
#define PF_STRIDE           (PF_GROUPS * GROUP_BYTES)
#define PF_ROWS             (SCREEN_ROWS + SPAN_HEXES * VIEW_HEX_Y)   /* ... and its rows (296) */
#define PF_BYTES            ((uint32_t)PF_STRIDE * (PF_ROWS + 1))   /* + a row for a fill's inclusive bottom */
#define GLIDE_X             5                    /* pixels a VBL: a hex in 6.4 VBLs across ... */
#define GLIDE_Y             4                    /* ... and rows: a hex in 6 VBLs down (a pass's two hexes, 12 VBLs: up
                                                  * with the hex borders, a pass takes 10) */
#define VIEW_W              SCREEN_PIXELS
#define VIEW_H              SCREEN_ROWS
#define WORD_BYTES          2

/* the STE's video (bytes) */
#define VIDEO_ADDR_HIGH     ((volatile uint8_t *)0xffff8201u)
#define VIDEO_ADDR_MID      ((volatile uint8_t *)0xffff8203u)
#define VIDEO_ADDR_LOW      ((volatile uint8_t *)0xffff820du)
#define VIDEO_COUNT_HIGH    ((volatile uint8_t *)0xffff8205u)
#define VIDEO_COUNT_MID     ((volatile uint8_t *)0xffff8207u)
#define VIDEO_COUNT_LOW     ((volatile uint8_t *)0xffff8209u)
#define LINE_WIDTH          ((volatile uint8_t *)0xffff820fu)   /* words added after each line */
#define HSCROLL             ((volatile uint8_t *)0xffff8265u)   /* pixels the line starts past its first group */
#define FETCH_EXTRA_WORDS   4                    /* with a pixel shift the video reads a group more each line */
#define BYTE_SHIFT          8

struct picture {
    uint8_t *base;
    int16_t x0, y0;                              /* its world corner */
    int16_t tx, ty;                              /* the view it glides to: the window's world corner */
};

static uint8_t *memory;
static uint8_t no_memory;
static struct picture pictures[2];
static volatile int8_t shown = -1, pending = -1; /* the picture on screen, the one the next VBL takes up */
static volatile uint8_t snap, ending;            /* the pending picture shown at its view at once; the playfield over */
static volatile int16_t at_x, at_y;              /* the display window's world corner */
static volatile int16_t window_x, window_y;      /* ...its place in the picture shown (window_x's low 4 bits: HSCROLL) */

/* the pictures, once (the terrain buffer's memory rule: enough left beside them, else none) */
static int take_memory(void)
{
    if (!memory && !no_memory) {
        memory = map_buffer_alloc(2 * PF_BYTES);
        no_memory = memory == 0;
        for (int n = 0; n < 2 && memory; n++)
            pictures[n].base = memory + n * PF_BYTES;
    }
    return memory != 0;
}

/* an STE's video and its blitter in use (the terrain's copies) */
static int machine_glides(void)
{
    return (ste_present & STE_VIDEO) && STE_USING(STE_BLITTER);
}

/* the machine glides: the terrain buffer tall enough for a picture (a short one, taken when memory or the blitter
 * was short, would refuse a vertical picture in mid-glide), the pictures' memory taken */
static int available(void)
{
    return machine_glides() && map_buffer_rows() >= PF_ROWS && take_memory();
}

int32_t playfield_memory(void)
{
    if (!machine_glides() || no_memory)
        return -1;
    return memory ? 0 : (int32_t)(2 * PF_BYTES);
}

/* one axis's step from `at`: STEP_HEXES times as far when the view stays inside 0 .. `last` */
static int16_t stride(int16_t at, int16_t step, int16_t last)
{
    int16_t to = (int16_t)(at + step * STEP_HEXES);
    return to >= 0 && to <= last ? (int16_t)(step * STEP_HEXES) : step;
}

void playfield_stride(int16_t *rows, int16_t *cols)
{
    if (!available())
        return;
    *rows = stride(view_row, *rows, VIEW_MAX_ROW);
    *cols = stride(view_col, *cols, VIEW_MAX_COL);
}

int16_t playfield_edge_step(int16_t moved)
{
    if (moved && playfield_behind()) {
        scroll_rows = scroll_cols = 0;
        return 0;
    }
    if (moved && !timer_event)
        playfield_stride(&scroll_rows, &scroll_cols);
    return moved;
}

static int16_t min3(int16_t a, int16_t b, int16_t c)
{
    int16_t m = a < b ? a : b;
    return m < c ? m : c;
}

static int16_t max3(int16_t a, int16_t b, int16_t c)
{
    int16_t m = a > b ? a : b;
    return m > c ? m : c;
}

static int16_t abs16(int16_t a)
{
    return a < 0 ? (int16_t)-a : a;
}

/* the hexes to draw beyond the view on one axis, toward the windows the picture holds from `lo` to `hi` (the view's
 * corner at `at`, a hex `hex` pixels): negative before the view, positive after it */
static int16_t grow(int16_t lo, int16_t hi, int16_t at, int16_t hex)
{
    if (lo < at)
        return (int16_t)-((at - lo + hex - 1) / hex);
    if (hi > at)
        return (int16_t)((hi - at + hex - 1) / hex);
    return 0;
}

/* one axis of the glide: `at` `step` pixels nearer `to` */
static int16_t glide(int16_t at, int16_t to, int16_t step)
{
    if (at < to)
        return (int16_t)(to - at < step ? to : at + step);
    if (at > to)
        return (int16_t)(at - to < step ? to : at - step);
    return at;
}

int playfield_behind(void)
{
    int8_t on = shown;
    if (on < 0)
        return 0;
    const struct picture *p = &pictures[on];
    return abs16((int16_t)(p->tx - at_x)) > LEAD_X || abs16((int16_t)(p->ty - at_y)) > LEAD_Y;
}

/* the picture taken up by the next VBL (the pass waits for it, as a swap waits for its VBL) */
static void show(int8_t n, int jump)
{
    while (ending)                               /* a usual swap's end not taken up yet (its VBL's queue skipped) */
        ;
    snap = (uint8_t)jump;
    pending = n;
    while (shown != n)
        ;
}

int playfield_pass(int16_t from_col, int16_t from_row, int marks_moving, slide_extras *draw, void *context)
{
    if (!available())
        return 0;
    int16_t tx = map_view_x(view_row), ty = map_view_y(view_col), ax, ay, otx, oty;
    int8_t on = shown;
    if (on < 0) {                                /* the usual screens show the view it steps from */
        if (from_col == view_col && from_row == view_row)
            return 0;
        ax = otx = map_view_x(from_row);
        ay = oty = map_view_y(from_col);
    } else {
        ax = at_x;
        ay = at_y;
        otx = pictures[on].tx;
        oty = pictures[on].ty;
        if (ax == tx && ay == ty && otx == tx && oty == ty)
            return 0;                            /* caught up: the usual drawing, whose swap ends the glide */
        if (otx == tx && oty == ty && from_col == view_col && from_row == view_row && !marks_moving) {
            if (draw)                            /* the picture shown goes to the view already: nothing new to draw */
                draw(context, SLIDE_ON_SCREEN);
            xbios_vsync();                       /* a pass a frame, as a swap would make it: the next step as soon as the
                                                  * display comes near enough (playfield_behind) */
            return 1;
        }
    }
    int16_t lo_x = min3(ax, otx, tx), hi_x = max3(ax, otx, tx), lo_y = min3(ay, oty, ty), hi_y = max3(ay, oty, ty);
    int16_t x0 = (int16_t)(lo_x & ~(PIXEL_GROUP - 1)), x1 = (int16_t)((hi_x + VIEW_W + PIXEL_GROUP - 1) & ~(PIXEL_GROUP - 1));
    int jump = (x1 - x0) / PIXEL_GROUP > PF_GROUPS || hi_y - lo_y + VIEW_H > PF_ROWS;
    if (jump) {                                  /* too far to glide: the view alone */
        lo_x = hi_x = tx, lo_y = hi_y = ty;
        x0 = (int16_t)(tx & ~(PIXEL_GROUP - 1));
        x1 = (int16_t)((tx + VIEW_W + PIXEL_GROUP - 1) & ~(PIXEL_GROUP - 1));
    }
    int8_t n = on == 0 ? 1 : 0;
    struct picture *p = &pictures[n];
    uint16_t groups = (uint16_t)((x1 - x0) / PIXEL_GROUP), rows = (uint16_t)(hi_y - lo_y + VIEW_H);
    if (!map_buffer_picture(map_current, x0, lo_y, groups, rows, p->base, PF_STRIDE))
        return 0;
    p->x0 = x0, p->y0 = lo_y, p->tx = tx, p->ty = ty;
    /* the board: the units and the marks over the picture's windows */
    uint8_t *back = screen_back;
    int16_t clip[4] = {clip_x_min, clip_x_max, clip_y_min, clip_y_max};
    int32_t clip_rows[2] = {clip_top_offset, clip_bottom_offset};
    screen_back = p->base;
    screen_stride = PF_STRIDE;
    set_clip_x(0, (int16_t)(groups * PIXEL_GROUP - 1));
    set_clip_y(0, (int16_t)rows);
    board_clip_bottom = (int16_t)rows;
    set_clip_rows(0, (int16_t)rows);             /* the glyphs' (screen_stride's rows) */
    draw_shifted_board(view_col, view_row, grow(lo_y, hi_y, ty, VIEW_HEX_Y), grow(lo_x, hi_x, tx, VIEW_HEX_X),
                       (int16_t)(tx - x0), (int16_t)(ty - lo_y), draw, context);
    board_clip_bottom = VIEW_CLIP_BOTTOM;
    screen_stride = SCREEN_ROW_BYTES;
    screen_back = back;
    set_clip_x(clip[0], clip[1]);
    set_clip_y(clip[2], clip[3]);
    clip_top_offset = clip_rows[0];
    clip_bottom_offset = clip_rows[1];
    if (draw)                                    /* what stays put on the screen: its state alone (hidden) */
        draw(context, SLIDE_ON_SCREEN);
    terrain_stale = 1;                           /* the usual screens' terrain (pak_screen_buffer) left behind */
    if (on < 0)                                  /* the first picture: the glide starts at the usual screen's view */
        at_x = ax, at_y = ay;
    show(n, jump);
    return 1;
}

/* the video's screen address (base and counter) at `address` */
static void point_video(uint32_t address)
{
    uint8_t high = (uint8_t)(address >> (2 * BYTE_SHIFT)), mid = (uint8_t)(address >> BYTE_SHIFT), low = (uint8_t)address;
    *VIDEO_ADDR_HIGH = high;
    *VIDEO_ADDR_MID = mid;
    *VIDEO_ADDR_LOW = low;
    *VIDEO_COUNT_HIGH = high;
    *VIDEO_COUNT_MID = mid;
    *VIDEO_COUNT_LOW = low;
}

/* the picture's byte at window place (x, y) */
static uint8_t *window_at(const struct picture *p, int16_t x, int16_t y)
{
    return p->base + (uint32_t)(uint16_t)y * PF_STRIDE + (x / PIXEL_GROUP) * GROUP_BYTES;
}

void playfield_off_sv(void)
{
    if (shown >= 0 || pending >= 0)
        ending = 1;
}

void playfield_reset_sv(void)
{
    if (!(ste_present & STE_VIDEO))
        return;
    *HSCROLL = 0;
    *LINE_WIDTH = 0;
}

void playfield_vbl(void)
{
    if (ending) {                                /* the usual screens back: the front screen, no shift or extra width */
        *HSCROLL = 0;
        *LINE_WIDTH = 0;
        point_video((uint32_t)(uintptr_t)screen_front);
        shown = pending = -1;
        ending = 0;
        return;
    }
    int8_t n = pending;
    if (n >= 0) {
        if (snap)
            at_x = pictures[n].tx, at_y = pictures[n].ty;
        shown = n;
        pending = -1;
    }
    if (shown < 0)
        return;
    const struct picture *p = &pictures[shown];
    at_x = glide(at_x, p->tx, GLIDE_X);
    at_y = glide(at_y, p->ty, GLIDE_Y);
    int16_t x = (int16_t)(at_x - p->x0), y = (int16_t)(at_y - p->y0);
    uint16_t shift = (uint16_t)(x & (PIXEL_GROUP - 1));
    point_video((uint32_t)(uintptr_t)window_at(p, x, y));
    *LINE_WIDTH = (uint8_t)((PF_STRIDE - SCREEN_ROW_BYTES) / WORD_BYTES - (shift ? FETCH_EXTRA_WORDS : 0));
    *HSCROLL = (uint8_t)shift;
    if ((x != window_x || y != window_y || n >= 0) && cursor_drawn_screen >= p->base && cursor_drawn_screen < p->base + PF_BYTES) {
        restore_cursor_background();             /* the pointer drawn at the last window: off, drawn again at this one */
        cursor_drawn_screen = 0;
    }
    window_x = x, window_y = y;
}

int playfield_gliding(void)
{
    return shown >= 0 || pending >= 0;
}

void playfield_settle_on_input(slide_extras *draw, void *context)
{
    if (!(last_key || mouse_buttons) || !playfield_gliding())
        return;
    draw_terrain(map_current, view_col, view_row, 1);
    draw(context, SLIDE_UNDER_UNITS);
    draw_board_units(view_col, view_row);
    draw(context, SLIDE_OVER_UNITS);
    swap_screens();
}

void playfield_lag(int16_t *dx, int16_t *dy)
{
    *dx = *dy = 0;
    if (shown >= 0)
        *dx = (int16_t)(at_x - map_view_x(view_row)), *dy = (int16_t)(at_y - map_view_y(view_col));
}

uint8_t *playfield_cursor_screen(uint8_t *front)
{
    int8_t on = shown;
    return on < 0 ? front : window_at(&pictures[on], window_x, window_y);
}

uint16_t playfield_cursor_stride(void)
{
    return shown < 0 ? SCREEN_ROW_BYTES : PF_STRIDE;
}

int16_t playfield_cursor_dx(void)
{
    return shown < 0 ? 0 : (int16_t)(window_x & (PIXEL_GROUP - 1));
}
#endif
