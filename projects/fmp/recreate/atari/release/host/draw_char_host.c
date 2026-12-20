/* draw_char (src/text.c), cut out by atari/release/test_fixes_host.py, on a host screen with a font of distinct bytes
 * (every glyph row a different value), opaque ink in every plane so a drawn row shows its glyph byte whole.
 *
 * Prints two lines, bug 20's two halves:
 *   "high byte: same|differs" -- 'A' drawn as 0x41 and as 0x0141 (a high byte a caller left): the original's glyph
 *     index kept it, reading a glyph 2 KB further on;
 *   "clipped: R rows match" -- 'A' drawn across the top clip (its first 3 rows above it): of the 5 rows below, how
 *     many show the glyph's own rows 3..7, as the unclipped draw does. The original moved the font on by the row's
 *     screen offset + 1 for each row cut, so the rows below came from elsewhere in the font;
 *   "tall clipped: R rows match" -- the same at double height (each glyph row drawn twice): of the 13 rows below. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "machine.h"
#include "gfx.h"
#include "text.h"

#define SCREEN_BYTES 32000
#define FONT_BYTES   0x10000                     /* room for any index the original's could reach */
#define STRIDE       160
#define DRAW_Y       40
#define CLIPPED_ROWS 3                            /* rows of the glyph above the clip */

uint16_t screen_stride = STRIDE;
int32_t clip_top_offset, clip_bottom_offset;
const uint8_t text_shifts[TEXT_SHIFT_ENTRIES] = {8, 7, 6, 5, 4, 3, 2, 1};
uint8_t text_ink_planes[PLANES] = {0xff, 0xff, 0xff, 0xff};
uint8_t text_paper_planes[PLANES];
int16_t text_opaque = 1, text_double_height;

static uint8_t screen[SCREEN_BYTES], font[FONT_BYTES], first[GLYPH_ROWS];

/* the byte drawn on glyph row `row` (x = 0: plane 0's word's high byte) */
static uint8_t drawn_row(int row)
{
    return screen[(DRAW_Y + row) * STRIDE];
}

int main(void)
{
    for (int n = 0; n < FONT_BYTES; n++)
        font[n] = (uint8_t)(((uint32_t)n * 2654435761u) >> 13);   /* no period a wrong offset could land on */
    clip_top_offset = 0, clip_bottom_offset = SCREEN_BYTES;
    draw_char('A', screen, font, 0, DRAW_Y);
    for (int row = 0; row < GLYPH_ROWS; row++)
        first[row] = drawn_row(row);
    memset(screen, 0, sizeof screen);
    draw_char(0x0100 | 'A', screen, font, 0, DRAW_Y);
    int same = 1;
    for (int row = 0; row < GLYPH_ROWS; row++)
        same &= drawn_row(row) == first[row];
    printf("high byte: %s\n", same ? "same" : "differs");

    memset(screen, 0, sizeof screen);
    clip_top_offset = (DRAW_Y + CLIPPED_ROWS - 1) * STRIDE;   /* rows at or above it are cut */
    draw_char('A', screen, font, 0, DRAW_Y);
    int match = 0;
    for (int row = CLIPPED_ROWS; row < GLYPH_ROWS; row++)
        match += drawn_row(row) == first[row];
    printf("clipped: %d rows match\n", match);

    static uint8_t tall_first[TALL_GLYPH_ROWS];
    text_double_height = 1;
    memset(screen, 0, sizeof screen);
    clip_top_offset = 0;
    draw_char('A', screen, font, 0, DRAW_Y);
    for (int row = 0; row < TALL_GLYPH_ROWS; row++)
        tall_first[row] = drawn_row(row);
    memset(screen, 0, sizeof screen);
    clip_top_offset = (DRAW_Y + CLIPPED_ROWS - 1) * STRIDE;
    draw_char('A', screen, font, 0, DRAW_Y);
    match = 0;
    for (int row = CLIPPED_ROWS; row < TALL_GLYPH_ROWS; row++)
        match += drawn_row(row) == tall_first[row];
    printf("tall clipped: %d rows match\n", match);
    return 0;
}
