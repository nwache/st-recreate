/* The 8x8 font renderer and the text drawers on it, native (batch 146): screens, fonts and strings are pointers, the
 * renderer's state is pinned where the original keeps it, most of it in TEXT beside the code ($2728A..$272B1).
 * Verified on target by atari/splice/test_splice.py (gen_batch18, 38, 52, 53 and others). */
#include "machine.h"
#include "gfx.h"
#include "menu.h"
#include "misc.h"
#include "hex.h"
#include "panels.h"
#include "players.h"
#include "crt0.h"
#include "text.h"
#include "screen.h"
#include "sprites.h"
#include "cursor.h"
#include "ikbd.h"
#include "tos.h"
#include "sched.h"
#include "fmp_at.h"
#include "text_font.h"

/* the 8x8 font in TEXT, pinned (batch 145: menu.c's fixup_font_glyphs reads it natively); the release build's own copy
 * from include/text_font.h (the pinned builds point at the original's) */
FMP_DATA_DECLARE(text_font);
#ifndef FMP_PINNED
uint8_t fmp_data_text_font[TEXT_FONT_BYTES] = TEXT_FONT_INITIALISER;
#endif
FMP_AT(0x2a604) uint8_t *text_font = (uint8_t *)(uintptr_t)FMP_DATA(0x272b2u, text_font);
FMP_AT(0x2a608) int16_t text_opaque = (int16_t)TEXT_OPAQUE_ON;
FMP_AT(0x2728a) uint8_t text_ink_planes[PLANES] = {0xff, 0xff, 0x00, 0xff};
FMP_AT(0x2728e) uint8_t text_paper_planes[PLANES];
FMP_AT(0x27292) int16_t text_double_height;
FMP_AT(0x2729c) char digit_buffer[DIGIT_BUFFER_BYTES];
FMP_AT(0x272a6) const uint8_t *gprintf_args;
FMP_AT(0x272aa) const uint8_t text_shifts[TEXT_SHIFT_ENTRIES] = {8, 7, 6, 5, 4, 3, 2, 1};
FMP_AT(0x29776) char round_banner[] = "ROUND 00";

/* $26FF8 (glue: d0 the colour; d1-d4 out): a word per plane, all ones when the colour has that plane's bit */
void colour_to_plane_masks(uint32_t colour, uint32_t *masks)
{
    for (int plane = 0; plane < PLANES; plane++)
        masks[plane] = (colour >> plane) & 1 ? PLANE_MASK_SET : 0;
}

/* set_text_colours' four plane bytes: each mask's low byte */
static void plane_bytes(uint8_t *out, int16_t colour)
{
    uint32_t masks[PLANES];
    colour_to_plane_masks((uint32_t)colour, masks);
    for (int plane = 0; plane < PLANES; plane++)
        out[plane] = (uint8_t)masks[plane];
}

/* $26F7C: the ink's and the paper's plane bytes */
void set_text_colours(int16_t ink, int16_t paper)
{
    plane_bytes(text_ink_planes, ink);
    plane_bytes(text_paper_planes, paper);
}

/* $2702A (asm, register glue: d0 = ch, a0 = screen, a1 = font, a2 = x, a3 = y): one glyph, its byte shifted
 * by text_shifts[x & 7] into the group's plane words (x & ODD_BYTE: from the group's low byte into the next
 * group's high byte), in the ink's planes over what is there, or opaque with the paper's behind. Rows are cut
 * at the clip rows (clip_top_offset / clip_bottom_offset from `screen`, compared as the unsigned addresses the
 * original compares). Two of the original's bugs, which the pinned builds keep and the release fixes (STATUS.md,
 * "Known bugs fixed", 20): the glyph index keeps ch's high byte (only the low byte has FIRST_GLYPH taken off), and a
 * row cut at the top moves the font pointer on by the row offset's low word + 1 -- what its `lea 1(a1,d0.w)` finds in
 * d0, not a glyph row -- so a character crossing the top clip shows other bytes below it. Double height reads each glyph row for the counter's runs of TALL_STAY, so the rows come
 * out unevenly stretched. */
void draw_char(uint16_t ch, uint8_t *screen, const uint8_t *font, int16_t x, int16_t y)
{
    if ((uint8_t)ch < FIRST_GLYPH)
        return;
    uintptr_t top = (uintptr_t)(screen + clip_top_offset), bottom = (uintptr_t)(screen + clip_bottom_offset);
    unsigned shift = text_shifts[x & (ODD_BYTE - 1)] & SHIFT_MASK;
#ifdef FMP_PINNED
    uint16_t glyph = (uint16_t)((ch & CH_HIGH_BYTE) | (uint8_t)(ch - FIRST_GLYPH));
#else
    /* fixes (STATUS.md, "Known bugs fixed", 20), the release's: the glyph from ch's low byte alone (the original kept
     * the high byte: a character passed with one drew bytes 2 KB on), and a row cut at the top clip below moves the font
     * on as a drawn row does */
    uint16_t glyph = (uint8_t)(ch - FIRST_GLYPH);
#endif
    font += (int16_t)(uint16_t)(glyph << GLYPH_BYTES_SHIFT);
    uint32_t row_offset = (uint32_t)SCREEN_STRIDE * (uint16_t)y;
    uint8_t *row = screen + (int16_t)(((uint16_t)x & (uint16_t)~(PIXEL_GROUP - 1)) >> 1) + row_offset;
    int opaque = text_opaque != 0, tall = text_double_height != 0;
    for (int16_t count = tall ? TALL_GLYPH_ROWS - 1 : GLYPH_ROWS - 1; count >= 0; count--, row += SCREEN_STRIDE) {
        if ((uintptr_t)row <= top) {
#ifdef FMP_PINNED
            font += (int16_t)(uint16_t)row_offset + 1;
#else
            if (!tall || !(count & TALL_STAY))
                font++;
#endif
            continue;
        }
        if ((uintptr_t)row >= bottom)
            return;
        uint8_t bits = *font;
        if (!tall || !(count & TALL_STAY))
            font++;
        uint16_t planes[PLANES], mask = 0;
        for (int plane = 0; plane < PLANES; plane++) {
            uint8_t byte = bits & text_ink_planes[plane];
            if (opaque)
                byte |= (uint8_t)~bits & text_paper_planes[plane];
            planes[plane] = shift < 16 ? (uint16_t)(byte << shift) : 0;   /* lsl.w by 16 or more clears the word */
            mask |= planes[plane];
        }
        unsigned turn = shift & 15;                                 /* rol.w turns by the count mod 16 */
        mask = opaque ? (uint16_t)((KEEP_BYTE << turn) | (KEEP_BYTE >> ((16 - turn) & 15))) : (uint16_t)~mask;
        if (!(x & ODD_BYTE)) {
            for (int plane = 0; plane < PLANES; plane++)
                wr16(row + 2 * plane, (uint16_t)((be16(row + 2 * plane) & mask) | planes[plane]));
            continue;
        }
        for (int plane = 0; plane < PLANES; plane++) {            /* the low byte into the next group's high byte */
            uint8_t *at = row + GROUP_BYTES + 2 * plane;
            *at = (uint8_t)((*at & mask) | planes[plane]);
        }
        for (int plane = 0; plane < PLANES; plane++) {            /* ...the high byte into this group's low byte */
            uint8_t *at = row + 1 + 2 * plane;
            *at = (uint8_t)((*at & (mask >> 8)) | (planes[plane] >> 8));
        }
    }
}

/* $26FCC: draw_char with the current font; d0 comes back as ch (draw_char keeps it) */
uint32_t draw_char_at(int16_t x, int16_t y, uint8_t *screen, int16_t ch)
{
    draw_char((uint16_t)ch, screen, text_font, x, y);
    return (uint16_t)ch;
}

/* a character on the back screen */
static void draw_back_char(int16_t x, int16_t y, int16_t ch)
{
    draw_char_at(x, y, screen_back, ch);
}

/* two digits, tens at x and units CHAR_PIXELS on: the quotient and remainder of a signed division (divs) */
static void draw_digit_pair(int16_t x, int16_t y, int16_t value, int16_t tens_blank)
{
    int16_t tens = (int16_t)(value / 10 + '0');
    draw_back_char(x, y, tens == '0' ? tens_blank : tens);
    draw_back_char((int16_t)(x + CHAR_PIXELS), y, (int16_t)(value % 10 + '0'));
}

/* $25DFC: value clamped to 0 .. 99, a leading zero shown as a space */
void draw_two_digits(int16_t x, int16_t y, int16_t value)
{
    if (value > TWO_DIGIT_MAX)
        value = TWO_DIGIT_MAX;
    if (value < 0)
        value = 0;
    draw_digit_pair(x, y, value, ' ');
}

/* $15CF2: the turn number as two digits, a leading zero kept */
void draw_turn_number(int16_t x, int16_t y)
{
    draw_digit_pair(x, y, turn_number, '0');
}

/* $14742: a path step's number in its hex: one digit centred, or two, skipped when the hex is too near a side */
void draw_hex_number(int16_t number, int16_t col, int16_t row)
{
    int16_t x = hex_screen_x(col, row), y = (int16_t)(hex_screen_y(col) + HEX_NUMBER_DY);
    if (number < 10) {
        if (x < HEX_NUMBER_X_MAX && x >= HEX_NUMBER_X_MIN)
            draw_back_char((int16_t)(x + HEX_NUMBER_DX), y, (int16_t)(number + '0'));
    } else if (x < HEX_NUMBERS_X_MAX && x >= HEX_NUMBERS_X_MIN) {
        draw_back_char((int16_t)(x + CHAR_PIXELS), y, (int16_t)(number / 10 + '0'));
        draw_back_char((int16_t)(x + 2 * CHAR_PIXELS), y, (int16_t)(number % 10 + '0'));
    }
}

/* $1E9B2: text in ink on paper (opaque), one CHAR_PIXELS cell a character from column col, up to a NUL or
 * TEXT_END */
void draw_text_cells(int16_t col, int16_t y, int16_t ink, int16_t paper, const char *text)
{
    set_text_colours(ink, paper);
    text_opaque = (int16_t)TEXT_OPAQUE_ON;
    for (; *text && *text != TEXT_END; text++, col++)
        draw_back_char((int16_t)(col << CELL_SHIFT), y, (uint8_t)*text);
}

/* $1EA0A (unreferenced): the same in one colour over what is there, each character ONE pixel right of the
 * last -- the original's x + 1, as it stands */
void draw_text_transparent(int16_t x, int16_t y, int16_t colour, const char *text)
{
    set_text_colours(colour, colour);
    text_opaque = 0;
    for (; *text && *text != TEXT_END; text++, x++)
        draw_back_char(x, y, (uint8_t)*text);
}

/* $146EE: the planned path's step numbers 0..last in their hexes, opaque ink on paper */
void draw_path_numbers(int16_t last)
{
    text_opaque = (int16_t)TEXT_OPAQUE_ON;
    set_text_colours(PATH_NUMBER_INK, PATH_NUMBER_PAPER);
    for (int16_t step = 0; step < (int16_t)(last + 1); step++)
        draw_hex_number(step, path_cols[step], path_rows[step]);
}

/* gprintf's pen: draw_char takes the x register's low word, and the pen moves on by CHAR_PIXELS a character */
struct pen {
    uint8_t *screen;
    const uint8_t *font;
    int32_t x;
    int16_t y;
};

/* gprintf_string ($26F54, glue): the string up to its NUL, the NUL itself handed to draw_char too */
static void pen_string(struct pen *pen, const char *text)
{
    for (;;) {
        uint8_t ch = (uint8_t)*text++;
        draw_char(ch, pen->screen, pen->font, (int16_t)pen->x, pen->y);
        if (!ch)
            return;
        pen->x += CHAR_PIXELS;
    }
}

/* $26F54 (glue: a5 the string, a0 the screen, a1 the font, a2 x, a3 y): pen_string from there (each character's
 * byte, with d0's bits 8-15 zero on entry as gprintf leaves them) */
void gprintf_string(const char *text, uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y)
{
    struct pen pen = {screen, font, (int32_t)x, y};
    pen_string(&pen, text);
}

/* the next argument: a word, zero-extended, or a long; gprintf_args moves past it */
static uint32_t next_argument(int is_long)
{
    const uint8_t *arg = gprintf_args;
    gprintf_args = arg + (is_long ? 4 : 2);
    return is_long ? be32(arg) : be16(arg);
}

/* $26F6C (glue: d0 value, d1 power, a5 out): the digit value / power by repeated subtraction stored at `out` --
 * a quotient past 9 gives the characters after '9', the byte wrapping -- and the remainder back (d0). A power of 0
 * never ends in the original; no caller passes one. */
uint32_t emit_decimal_digit(uint32_t value, uint32_t power, char *out)
{
    *out = (char)('0' + value / power);
    return value % power;
}

/* gprintf_long6 / _word5 / _word3 ($26EAE..): the digits from `power` down by emit_decimal_digit, NUL-ended in
 * digit_buffer; the leading zeros become spaces, the last kept as '0' when all are; then drawn. In the pinned builds,
 * as the original, a value too wide for its digits draws the characters after '9', and a first digit that wraps to
 * NUL puts that '0' in the byte before the buffer (clip_bottom_offset's low byte); the release shows the field's
 * largest instead (STATUS.md, "Known bugs fixed", 8). */
static void pen_number(struct pen *pen, uint32_t value, uint32_t power)
{
#ifndef FMP_PINNED
    /* A FIX OF THE ORIGINAL, in the release build only (STATUS.md, "Known bugs fixed", 8): a value too wide for its
     * digits drew the characters after '9' for its first digit, and a first digit that wrapped to NUL wrote a '0' into
     * the byte before digit_buffer. The release shows such a value as the field's largest (999, 99999, 999999). */
    if (value / power > DIGIT_MAX)
        value = power * (DIGIT_MAX + 1) - 1;
#endif
    char *at = digit_buffer;
    for (; power; power /= 10)
        value = emit_decimal_digit(value, power, at++);
    *at = 0;
    for (at = digit_buffer; *at++ == '0';)
        at[-1] = ' ';
    if (!at[-1])
        at[-2] = '0';
    pen_string(pen, digit_buffer);
}

/* gprintf_word3 / _word5 / _long6 ($26ED0, $26EEA, $26EAE; glue: a0 the screen, a1 the font, a2 x, a3 y): the next
 * argument (a word, a word, a long) in 3, 5 or 6 digits, leading zeros as spaces, drawn; the cursor past it */
static void gprintf_number(uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y, int is_long, uint32_t power)
{
    struct pen pen = {screen, font, (int32_t)x, y};
    pen_number(&pen, next_argument(is_long), power);
}

void gprintf_word3(uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y)
{
    gprintf_number(screen, font, x, y, 0, WORD3_FIRST_POWER);
}

void gprintf_word5(uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y)
{
    gprintf_number(screen, font, x, y, 0, WORD5_FIRST_POWER);
}

void gprintf_long6(uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y)
{
    gprintf_number(screen, font, x, y, 1, LONG6_FIRST_POWER);
}

/* a hex digit's value: '0'-'9' (and ':', 10), then letters from 'A' (the original's sub.b, then subq.w past 10) */
static uint16_t hex_digit_value(uint8_t digit)
{
    uint8_t value = (uint8_t)(digit - '0');
    return (uint16_t)(value > HEX_DIGIT_MAX ? value - HEX_LETTER_GAP : value);
}

/* $26E9C (glue: a4 the character): its hex digit value (d0's low word -- with d0's bits 8-15 zero on entry, as
 * gprintf leaves them and the harness enters with d0 = 0) */
uint32_t parse_hex_digit(const char *at)
{
    return hex_digit_value((uint8_t)*at);
}

/* gprintf's colour directives: the digit's low four bits */
static int16_t hex_colour(uint8_t digit)
{
    return (int16_t)(hex_digit_value(digit) & COLOUR_BITS);
}

/* $26D66 (asm): the format drawn at (x, y) with the current font, its arguments read from `args` on (the
 * original's varargs words, big-endian as the 68000 pushes them); double height off to start with. Every character
 * -- a control character too, which draw_char skips -- moves the pen on; a NUL after % is drawn as one and the walk
 * goes on past it. */
uint32_t gprintf(int16_t x, int16_t y, uint8_t *screen, const char *format, const void *args)
{
    struct pen pen = {screen, text_font, x, y};
    gprintf_args = args;
    text_double_height = 0;
    for (uint8_t ch; (ch = (uint8_t)*format++);) {
        if (ch == '%') {
            ch = (uint8_t)*format++;
            switch (ch) {
            case 'o': pen_number(&pen, next_argument(0), WORD3_FIRST_POWER); continue;
            case 'd': pen_number(&pen, next_argument(0), WORD5_FIRST_POWER); continue;
            case 'l': pen_number(&pen, next_argument(1), LONG6_FIRST_POWER); continue;
            case 's': pen_string(&pen, (const char *)(uintptr_t)next_argument(1)); continue;
            case 'I': text_opaque = 0; continue;
            case 'N': text_opaque = (int16_t)TEXT_OPAQUE_ON; continue;
            case 'F': plane_bytes(text_paper_planes, hex_colour((uint8_t)*format++)); continue;
            case 'C': plane_bytes(text_ink_planes, hex_colour((uint8_t)*format++)); continue;
            case 'D': text_double_height = 1; continue;
            default: break;                     /* '%' and anything else: drawn */
            }
        }
        draw_char(ch, pen.screen, pen.font, (int16_t)pen.x, pen.y);
        pen.x += CHAR_PIXELS;
    }
    return 0;
}

/* $25C6A: the row's bar, the player's emblem, the astronef, ore and tank icons, the unit and ore counts, the
 * total units + 2 x ore (its hundreds digit when over 100), and a swatch in the astronef slot's colour for
 * each astronef the player held as the turn began */
void draw_score_row(int16_t player, int16_t y, int16_t units, int16_t ore)
{
    draw_message_bar(SCORE_BAR_X, y, SCORE_BAR_WIDTH);
    draw_sprite((int16_t)(player - 1), SCORE_EMBLEM_X, (int16_t)(y + SCORE_ICON_DY), screen_back, emblem_sprites);
    draw_sprite(0, SCORE_ASTRONEF_X, (int16_t)(y + SCORE_ICON_DY), screen_back, score_astronef_sprites);
    draw_sprite(0, SCORE_COUNTS_X, y, screen_back, ore_sprites);
    int16_t tank_y = (int16_t)(y + unit_sprite_dy[SCORE_TANK_SPRITE] + SCORE_TANK_DY);
    draw_sprite(SCORE_TANK_SPRITE, SCORE_COUNTS_X, tank_y, screen_back, unit_sprites);
    draw_two_digits(SCORE_COUNT_X, (int16_t)(y + SCORE_UNITS_DY), units);
    draw_two_digits(SCORE_COUNT_X, (int16_t)(y + SCORE_ORE_DY), ore);
    int16_t total = (int16_t)((int16_t)(ore << 1) + units);
    if (total > 100)
        draw_back_char(SCORE_HUNDREDS_X, (int16_t)(y + SCORE_TOTAL_DY), (int16_t)(total / 100 + '0'));
    draw_two_digits(SCORE_TOTAL_X, (int16_t)(y + SCORE_TOTAL_DY), (int16_t)(total % 100));
    int16_t swatch_y = (int16_t)(y + SCORE_SWATCH_DY);
    for (int16_t slot = 1; slot <= num_players; slot++) {
        if (astronef_owner_at_start[slot] != player)
            continue;
        fill_rect(SCORE_EMBLEM_X + 1, swatch_y, SCORE_EMBLEM_X + 2, (int16_t)(swatch_y + SCORE_SWATCH_ROWS), player_colours[slot]);
        swatch_y = (int16_t)(swatch_y + SCORE_SWATCH_STEP);
    }
}

/* $170C4: text centred on a message bar 4 characters wider than it, at row y */
void show_message_at(const char *text, int16_t y)
{
    const char *args[] = {text};                  /* gprintf's one argument, the string */
    int16_t width = (int16_t)((int16_t)(crt_strlen(text) + MESSAGE_PADDING) << CELL_SHIFT);
    int16_t x = (int16_t)((int16_t)(SCREEN_PIXELS - width) / 2);
    draw_message_bar(x, y, (int16_t)(width >> CELL_SHIFT));
    gprintf((int16_t)(x + MESSAGE_TEXT_DX), (int16_t)(y + MESSAGE_TEXT_DY), screen_back, MESSAGE_FORMAT, args);
}

/* $170B0: the same at MESSAGE_Y */
void show_message(const char *text)
{
    show_message_at(text, MESSAGE_Y);
}

/* the banners' start: the cursor hidden, a VBL, the front screen copied to the back to draw on */
static void banner_backdrop(void)
{
    set_mouse_hidden(1);
    xbios_vsync();
    copy_32000_bytes(screen_front, screen_back);
}

/* $1704E: the current player's name as a banner, shown for up to BANNER_FRAMES VBLs or until a press */
void show_player_banner(void)
{
    banner_backdrop();
    show_message(player_names[current_player]);
    swap_screens();
    for (int16_t frames = 0; frames < BANNER_FRAMES; frames++) {
        xbios_vsync();
        uint16_t pressed;                             /* select_poll: each poll counted at poll_select_input's site, as a */
        if (!select_poll(&pressed) || pressed)   /* caller's scripted input (human_deploy's) counts the original's */
            return;
    }
}

/* $10580: "ROUND nn" with the turn number (two digits by divs, as the original: a quotient past 9 is no digit) */
void show_round_banner(void)
{
    banner_backdrop();
    round_banner[ROUND_TENS] = (char)(turn_number / 10 + '0');
    round_banner[ROUND_TENS + 1] = (char)(turn_number % 10 + '0');
    show_message(round_banner);
    swap_screens();
}

/* show_message_wait's two waits on mouse_buttons (the IKBD interrupt writes it), at the instructions re-reading it */
#define BUTTONS_UP_WAIT_PC  0x1ec86u
#define BUTTONS_DOWN_WAIT_PC 0x1ec8eu

/* $1EC4E: `text` as a banner until a mouse button is released and pressed again, then the cursor shown */
void show_message_wait(const char *text)
{
    banner_backdrop();
    show_message(text);
    swap_screens();
    if (!sched_wait8(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), 0, BUTTONS_UP_WAIT_PC))
        return;
    uint16_t buttons;
    do
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), BUTTONS_DOWN_WAIT_PC, &buttons))
            return;
    while (!(buttons >> 8));                     /* mouse_buttons is the word's high byte */
    set_mouse_hidden(0);
}
