/* overview_screen (src/overview.c), cut out by atari/release/test_fixes_host.py with its key table, against stubs of
 * everything it calls: no key, no button, and the turn timer already run out, so the loop makes one pass and ends.
 * fmp_regs.d4 -- what the caller left in d4 -- is nonzero, as turn_landing leaves it from the second player on.
 *
 * Prints "draws D, release waits W": D the draw_overview calls with redraw set (the full draw before the loop is
 * one), W the overview_released waits. The original takes d4 for the first pass's redraw flag (bug 19): a second full
 * draw and a release wait the release does not make. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "machine.h"
#include "misc.h"
#include "gfx.h"
#include "menu.h"
#include "players.h"
#include "panels.h"
#include "text.h"
#include "screen.h"
#include "cursor.h"
#include "ikbd.h"
#include "board_view.h"
#include "sched.h"
#include "regs.h"

int full_draws, release_waits;

/* the globals overview_screen reads and writes */
int16_t board_scroll_x, board_scroll_y, panel_buttons_enabled, view_row, view_col, text_opaque;
int16_t minimap_frame_x, minimap_frame_y, minimap_frame_w, minimap_frame_h;
volatile int16_t timer_event = 1;
volatile uint8_t last_key;
volatile int16_t mouse_x, mouse_y;
uint8_t *screen_front, *screen_back;
fmp_regs_t fmp_regs;
const int16_t overview_legend_rects[OVERVIEW_LEGEND_ENTRIES][RECT_ENTRY_WORDS];

/* what it calls */
const uint16_t *set_mouse_cursor_shape(int16_t shape, const uint16_t *custom) { (void)shape; return custom; }
void tide_colours(void) {}
void draw_overview(int16_t redraw) { full_draws += redraw != 0; }
void swap_screens(void) {}
void copy_32000_bytes(const uint8_t *src, uint8_t *dst) { (void)src, (void)dst; }
int select_poll(uint16_t *pressed) { *pressed = 0; return 1; }
int16_t find_rect_at(int16_t x, int16_t y, const int16_t *table) { (void)x, (void)y, (void)table; return RECT_NONE; }
int sched_wait8(uint8_t *image, uint32_t addr, uint8_t until, uint32_t site_pc) { (void)image, (void)addr, (void)until, (void)site_pc; return 1; }
void set_text_colours(int16_t ink, int16_t paper) { (void)ink, (void)paper; }
void draw_timer(int16_t x, int16_t y) { (void)x, (void)y; }
void draw_rect(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour) { (void)x0, (void)y0, (void)x1, (void)y1, (void)colour; }

void overview_screen(void);

int main(void)
{
    fmp_regs.d4 = 0x1234;                        /* a hex column, say: what the caller's loop left there */
    overview_screen();
    printf("draws %d, release waits %d\n", full_draws, release_waits);
    return 0;
}
