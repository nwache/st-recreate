/* The 8x8 font renderer, verified against the original by test/test_catalog.py (gen_batch18.py). */
#include "machine.h"
#include "gfx.h"
#include "menu.h"
#include "misc.h"
#include "hex.h"
#include "panels.h"
#include "players.h"
#include "crt0.h"
#include "frame.h"
#include "text.h"
#include "screen.h"
#include "cursor.h"
#include "tos.h"
#include "sched.h"
#include "fmp_at.h"

/* the 8x8 font in TEXT, pinned (batch 145: menu.c's fixup_font_glyphs reads it natively) */
FMP_AT(0x2a604) uint8_t *text_font = (uint8_t *)(uintptr_t)FMP_ADDR(0x272b2u);

/* $26FF8 (glue: d0 the colour; d1-d4 out): a word per plane, all ones when the colour has that plane's bit */
void colour_to_plane_masks(uint8_t *image, uint32_t colour, uint32_t *masks)
{
    (void)image;
    for (int plane = 0; plane < PLANES; plane++)
        masks[plane] = (colour >> plane) & 1 ? PLANE_MASK_SET : 0;
}

/* set_text_colours' four plane bytes: each mask's low byte */
static void plane_bytes(uint8_t *image, uint32_t out, int16_t colour)
{
    uint32_t masks[PLANES];
    colour_to_plane_masks(image, (uint32_t)colour, masks);
    for (uint32_t plane = 0; plane < PLANES; plane++)
        image[out + plane] = (uint8_t)masks[plane];
}

/* $26F7C: the ink's and the paper's plane bytes */
void set_text_colours(uint8_t *image, int16_t ink, int16_t paper)
{
    plane_bytes(image, TEXT_INK_PLANES, ink);
    plane_bytes(image, TEXT_PAPER_PLANES, paper);
}

/* $2702A (asm, register glue: d0 = ch, a0 = screen, a1 = font, a2 = x, a3 = y): one glyph, its byte shifted
 * by TEXT_SHIFTS[x & 7] into the group's plane words (x & ODD_BYTE: from the group's low byte into the next
 * group's high byte), in the ink's planes over what is there, or opaque with the paper's behind. Rows are cut
 * at the clip rows (CLIP_TOP_OFFSET / CLIP_BOTTOM_OFFSET from `screen`). Two of the original's quirks are
 * kept: the glyph index keeps ch's high byte (only the low byte has FIRST_GLYPH taken off), and a row cut at
 * the top moves the font pointer on by the row offset's low word + 1 -- what its `lea 1(a1,d0.w)` finds in d0,
 * not a glyph row -- so a character crossing the top clip shows other bytes below it. Double height reads
 * each glyph row for the counter's runs of TALL_STAY, so the rows come out unevenly stretched. */
void draw_char(uint8_t *image, uint16_t ch, uint32_t screen, uint32_t font, int16_t x, int16_t y)
{
    if ((uint8_t)ch < FIRST_GLYPH)
        return;
    uint32_t top = screen + be32(image + CLIP_TOP_OFFSET), bottom = screen + be32(image + CLIP_BOTTOM_OFFSET);
    unsigned shift = image[TEXT_SHIFTS + (uint32_t)(x & (ODD_BYTE - 1))] & SHIFT_MASK;
    uint16_t glyph = (uint16_t)((ch & CH_HIGH_BYTE) | (uint8_t)(ch - FIRST_GLYPH));
    font += (uint32_t)(int32_t)(int16_t)(uint16_t)(glyph << GLYPH_BYTES_SHIFT);
    uint32_t row_offset = (uint32_t)SCREEN_ROW_BYTES * (uint16_t)y;
    uint32_t row = screen + (uint32_t)(int32_t)(int16_t)(((uint16_t)x & (uint16_t)~(PIXEL_GROUP - 1)) >> 1) + row_offset;
    int opaque = be16(image + TEXT_OPAQUE) != 0, tall = be16(image + TEXT_DOUBLE_HEIGHT) != 0;
    for (int16_t count = tall ? TALL_GLYPH_ROWS - 1 : GLYPH_ROWS - 1; count >= 0; count--, row += SCREEN_ROW_BYTES) {
        if (row <= top) {
            font += (uint32_t)(int32_t)(int16_t)(uint16_t)row_offset + 1;
            continue;
        }
        if (row >= bottom)
            return;
        uint8_t bits = image[font];
        if (!tall || !(count & TALL_STAY))
            font++;
        uint16_t planes[PLANES], mask = 0;
        for (uint32_t plane = 0; plane < PLANES; plane++) {
            uint8_t byte = bits & image[TEXT_INK_PLANES + plane];
            if (opaque)
                byte |= (uint8_t)~bits & image[TEXT_PAPER_PLANES + plane];
            planes[plane] = shift < 16 ? (uint16_t)(byte << shift) : 0;   /* lsl.w by 16 or more clears the word */
            mask |= planes[plane];
        }
        unsigned turn = shift & 15;                                 /* rol.w turns by the count mod 16 */
        mask = opaque ? (uint16_t)((KEEP_BYTE << turn) | (KEEP_BYTE >> ((16 - turn) & 15))) : (uint16_t)~mask;
        if (!(x & ODD_BYTE)) {
            for (uint32_t plane = 0; plane < PLANES; plane++)
                wr16(image + row + 2 * plane, (uint16_t)((be16(image + row + 2 * plane) & mask) | planes[plane]));
            continue;
        }
        for (uint32_t plane = 0; plane < PLANES; plane++) {       /* the low byte into the next group's high byte */
            uint32_t at = row + GROUP_BYTES + 2 * plane;
            image[at] = (uint8_t)((image[at] & mask) | planes[plane]);
        }
        for (uint32_t plane = 0; plane < PLANES; plane++) {       /* ...the high byte into this group's low byte */
            uint32_t at = row + 1 + 2 * plane;
            image[at] = (uint8_t)((image[at] & (mask >> 8)) | (planes[plane] >> 8));
        }
    }
}

/* $26FCC: draw_char with the current font; d0 comes back as ch (draw_char keeps it) */
uint32_t draw_char_at(uint8_t *image, int16_t x, int16_t y, uint32_t screen, int16_t ch)
{
    draw_char(image, (uint16_t)ch, screen, be32(image + TEXT_FONT_PTR), x, y);
    return (uint16_t)ch;
}

/* a character on the back screen */
static void draw_back_char(uint8_t *image, int16_t x, int16_t y, int16_t ch)
{
    draw_char_at(image, x, y, be32(image + SCREEN_BACK_PTR), ch);
}

/* two digits, tens at x and units CHAR_PIXELS on: the quotient and remainder of a signed division (divs) */
static void draw_digit_pair(uint8_t *image, int16_t x, int16_t y, int16_t value, int16_t tens_blank)
{
    int16_t tens = (int16_t)(value / 10 + '0');
    draw_back_char(image, x, y, tens == '0' ? tens_blank : tens);
    draw_back_char(image, (int16_t)(x + CHAR_PIXELS), y, (int16_t)(value % 10 + '0'));
}

/* $25DFC: value clamped to 0 .. 99, a leading zero shown as a space */
void draw_two_digits(uint8_t *image, int16_t x, int16_t y, int16_t value)
{
    if (value > TWO_DIGIT_MAX)
        value = TWO_DIGIT_MAX;
    if (value < 0)
        value = 0;
    draw_digit_pair(image, x, y, value, ' ');
}

/* $15CF2: the turn number as two digits, a leading zero kept */
void draw_turn_number(uint8_t *image, int16_t x, int16_t y)
{
    draw_digit_pair(image, x, y, (int16_t)be16(image + TURN_NUMBER), '0');
}

/* $14742: a path step's number in its hex: one digit centred, or two, skipped when the hex is too near a side */
void draw_hex_number(uint8_t *image, int16_t number, int16_t col, int16_t row)
{
    int16_t x = hex_screen_x(col, row), y = (int16_t)(hex_screen_y(col) + HEX_NUMBER_DY);
    if (number < 10) {
        if (x < HEX_NUMBER_X_MAX && x >= HEX_NUMBER_X_MIN)
            draw_back_char(image, (int16_t)(x + HEX_NUMBER_DX), y, (int16_t)(number + '0'));
    } else if (x < HEX_NUMBERS_X_MAX && x >= HEX_NUMBERS_X_MIN) {
        draw_back_char(image, (int16_t)(x + CHAR_PIXELS), y, (int16_t)(number / 10 + '0'));
        draw_back_char(image, (int16_t)(x + 2 * CHAR_PIXELS), y, (int16_t)(number % 10 + '0'));
    }
}

/* $1E9B2: text in ink on paper (opaque), one CHAR_PIXELS cell a character from column col, up to a NUL or
 * TEXT_END */
void draw_text_cells(uint8_t *image, int16_t col, int16_t y, int16_t ink, int16_t paper, uint32_t text)
{
    set_text_colours(image, ink, paper);
    wr16(image + TEXT_OPAQUE, TEXT_OPAQUE_ON);
    for (; image[text] && image[text] != TEXT_END; text++, col++)
        draw_back_char(image, (int16_t)(col << CELL_SHIFT), y, image[text]);
}

/* $1EA0A (unreferenced): the same in one colour over what is there, each character ONE pixel right of the
 * last -- the original's x + 1, as it stands */
void draw_text_transparent(uint8_t *image, int16_t x, int16_t y, int16_t colour, uint32_t text)
{
    set_text_colours(image, colour, colour);
    wr16(image + TEXT_OPAQUE, 0);
    for (; image[text] && image[text] != TEXT_END; text++, x++)
        draw_back_char(image, x, y, image[text]);
}

/* $146EE: the planned path's step numbers 0..last in their hexes, opaque ink on paper */
void draw_path_numbers(uint8_t *image, int16_t last)
{
    wr16(image + TEXT_OPAQUE, TEXT_OPAQUE_ON);
    set_text_colours(image, PATH_NUMBER_INK, PATH_NUMBER_PAPER);
    for (int16_t step = 0; step < (int16_t)(last + 1); step++)
        draw_hex_number(image, step, image[PATH_COLS + (uint32_t)(int32_t)step], image[PATH_ROWS + (uint32_t)(int32_t)step]);
}

/* gprintf's pen: draw_char takes the x register's low word, and the pen moves on by CHAR_PIXELS a character */
struct pen {
    uint32_t screen, font;
    int32_t x;
    int16_t y;
};

/* gprintf_string ($26F54, glue): the string up to its NUL, the NUL itself handed to draw_char too */
static void pen_string(uint8_t *image, struct pen *pen, uint32_t text)
{
    for (;;) {
        uint8_t ch = image[text++];
        draw_char(image, ch, pen->screen, pen->font, (int16_t)pen->x, pen->y);
        if (!ch)
            return;
        pen->x += CHAR_PIXELS;
    }
}

/* $26F54 (glue: a5 the string, a0 the screen, a1 the font, a2 x, a3 y): pen_string from there (each character's
 * byte, with d0's bits 8-15 zero on entry as gprintf leaves them) */
void gprintf_string(uint8_t *image, uint32_t text, uint32_t screen, uint32_t font, uint32_t x, int16_t y)
{
    struct pen pen = {screen, font, (int32_t)x, y};
    pen_string(image, &pen, text);
}

/* the next argument: a word, zero-extended, or a long; GPRINTF_ARGS moves past it */
static uint32_t next_argument(uint8_t *image, int is_long)
{
    uint32_t args = be32(image + GPRINTF_ARGS), value = is_long ? be32(image + args) : be16(image + args);
    wr32(image + GPRINTF_ARGS, args + (is_long ? 4u : 2u));
    return value;
}

/* $26F6C (glue: d0 value, d1 power, a5 out): the digit value / power by repeated subtraction stored at `out` --
 * a quotient past 9 gives the characters after '9', the byte wrapping -- and the remainder back (d0). A power of 0
 * never ends in the original; no caller passes one. */
uint32_t emit_decimal_digit(uint8_t *image, uint32_t value, uint32_t power, uint32_t out)
{
    image[out] = (uint8_t)('0' + value / power);
    return value % power;
}

/* gprintf_long6 / _word5 / _word3 ($26EAE..): the digits from `power` down by emit_decimal_digit, NUL-ended in
 * DIGIT_BUFFER; the leading zeros become spaces, the last kept as '0' when all are; then drawn */
static void pen_number(uint8_t *image, struct pen *pen, uint32_t value, uint32_t power)
{
    uint32_t at = DIGIT_BUFFER;
    for (; power; power /= 10)
        value = emit_decimal_digit(image, value, power, at++);
    image[at] = 0;
    for (at = DIGIT_BUFFER; image[at++] == '0';)
        image[at - 1] = ' ';
    if (!image[at - 1])
        image[at - 2] = '0';
    pen_string(image, pen, DIGIT_BUFFER);
}

/* gprintf_word3 / _word5 / _long6 ($26ED0, $26EEA, $26EAE; glue: a0 the screen, a1 the font, a2 x, a3 y): the next
 * argument (a word, a word, a long) in 3, 5 or 6 digits, leading zeros as spaces, drawn; the cursor past it */
static void gprintf_number(uint8_t *image, uint32_t screen, uint32_t font, uint32_t x, int16_t y, int is_long, uint32_t power)
{
    struct pen pen = {screen, font, (int32_t)x, y};
    pen_number(image, &pen, next_argument(image, is_long), power);
}

void gprintf_word3(uint8_t *image, uint32_t screen, uint32_t font, uint32_t x, int16_t y)
{
    gprintf_number(image, screen, font, x, y, 0, WORD3_FIRST_POWER);
}

void gprintf_word5(uint8_t *image, uint32_t screen, uint32_t font, uint32_t x, int16_t y)
{
    gprintf_number(image, screen, font, x, y, 0, WORD5_FIRST_POWER);
}

void gprintf_long6(uint8_t *image, uint32_t screen, uint32_t font, uint32_t x, int16_t y)
{
    gprintf_number(image, screen, font, x, y, 1, LONG6_FIRST_POWER);
}

/* a hex digit's value: '0'-'9' (and ':', 10), then letters from 'A' (the original's sub.b, then subq.w past 10) */
static uint16_t hex_digit_value(uint8_t digit)
{
    uint8_t value = (uint8_t)(digit - '0');
    return (uint16_t)(value > HEX_DIGIT_MAX ? value - HEX_LETTER_GAP : value);
}

/* $26E9C (glue: a4 the character): its hex digit value (d0's low word -- with d0's bits 8-15 zero on entry, as
 * gprintf leaves them and the harness enters with d0 = 0) */
uint32_t parse_hex_digit(uint8_t *image, uint32_t at)
{
    return hex_digit_value(image[at]);
}

/* gprintf's colour directives: the digit's low four bits */
static int16_t hex_colour(uint8_t digit)
{
    return (int16_t)(hex_digit_value(digit) & COLOUR_BITS);
}

/* $26D66 (asm): the format drawn at (x, y) with the current font, its arguments read from `args` on (the
 * image address of the original's varargs words); double height off to start with. Every character -- a
 * control character too, which draw_char skips -- moves the pen on; a NUL after % is drawn as one and the
 * walk goes on past it. */
uint32_t gprintf(uint8_t *image, int16_t x, int16_t y, uint32_t screen, uint32_t format, uint32_t args)
{
    struct pen pen = {screen, be32(image + TEXT_FONT_PTR), x, y};
    wr32(image + GPRINTF_ARGS, args);
    wr16(image + TEXT_DOUBLE_HEIGHT, 0);
    for (uint8_t ch; (ch = image[format++]);) {
        if (ch == '%') {
            ch = image[format++];
            switch (ch) {
            case 'o': pen_number(image, &pen, next_argument(image, 0), WORD3_FIRST_POWER); continue;
            case 'd': pen_number(image, &pen, next_argument(image, 0), WORD5_FIRST_POWER); continue;
            case 'l': pen_number(image, &pen, next_argument(image, 1), LONG6_FIRST_POWER); continue;
            case 's': pen_string(image, &pen, next_argument(image, 1)); continue;
            case 'I': wr16(image + TEXT_OPAQUE, 0); continue;
            case 'N': wr16(image + TEXT_OPAQUE, TEXT_OPAQUE_ON); continue;
            case 'F': plane_bytes(image, TEXT_PAPER_PLANES, hex_colour(image[format++])); continue;
            case 'C': plane_bytes(image, TEXT_INK_PLANES, hex_colour(image[format++])); continue;
            case 'D': wr16(image + TEXT_DOUBLE_HEIGHT, 1); continue;
            default: break;                     /* '%' and anything else: drawn */
            }
        }
        draw_char(image, ch, pen.screen, pen.font, (int16_t)pen.x, pen.y);
        pen.x += CHAR_PIXELS;
    }
    return 0;
}

/* $25C6A: the row's bar, the player's emblem, the astronef, ore and tank icons, the unit and ore counts, the
 * total units + 2 x ore (its hundreds digit when over 100), and a swatch in the astronef slot's colour for
 * each astronef the player held as the turn began */
void draw_score_row(uint8_t *image, int16_t player, int16_t y, int16_t units, int16_t ore)
{
    draw_message_bar(image, SCORE_BAR_X, y, SCORE_BAR_WIDTH);
    draw_back_sprite(image, (int16_t)(player - 1), SCORE_EMBLEM_X, (int16_t)(y + SCORE_ICON_DY), EMBLEM_SPRITES);
    draw_back_sprite(image, 0, SCORE_ASTRONEF_X, (int16_t)(y + SCORE_ICON_DY), SCORE_ASTRONEF_SPRITES);
    draw_back_sprite(image, 0, SCORE_COUNTS_X, y, ORE_SPRITES);
    int16_t tank_dy = (int16_t)be16(image + UNIT_SPRITE_DY + 2u * SCORE_TANK_SPRITE);
    draw_back_sprite(image, SCORE_TANK_SPRITE, SCORE_COUNTS_X, (int16_t)(y + tank_dy + SCORE_TANK_DY), UNIT_SPRITES);
    draw_two_digits(image, SCORE_COUNT_X, (int16_t)(y + SCORE_UNITS_DY), units);
    draw_two_digits(image, SCORE_COUNT_X, (int16_t)(y + SCORE_ORE_DY), ore);
    int16_t total = (int16_t)((int16_t)(ore << 1) + units);
    if (total > 100)
        draw_back_char(image, SCORE_HUNDREDS_X, (int16_t)(y + SCORE_TOTAL_DY), (int16_t)(total / 100 + '0'));
    draw_two_digits(image, SCORE_TOTAL_X, (int16_t)(y + SCORE_TOTAL_DY), (int16_t)(total % 100));
    int16_t swatch_y = (int16_t)(y + SCORE_SWATCH_DY);
    for (int16_t slot = 1; slot <= (int16_t)be16(image + NUM_PLAYERS); slot++) {
        uint32_t word = 2u * (uint32_t)(int32_t)slot;
        if ((int16_t)be16(image + ASTRONEF_OWNER_AT_START + word) != player)
            continue;
        fill_rect(SCORE_EMBLEM_X + 1, swatch_y, SCORE_EMBLEM_X + 2, (int16_t)(swatch_y + SCORE_SWATCH_ROWS), (int16_t)be16(image + PLAYER_COLOURS + word));
        swatch_y = (int16_t)(swatch_y + SCORE_SWATCH_STEP);
    }
}

/* $170C4: text centred on a message bar 4 characters wider than it, at row y */
void show_message_at(uint8_t *image, uint32_t text, int16_t y)
{
    FRAME_ARRAY(args, GPRINTF_LONG_ARG);
    int16_t width = (int16_t)((int16_t)(crt_strlen((const char *)(image + text)) + MESSAGE_PADDING) << CELL_SHIFT);
    int16_t x = (int16_t)((int16_t)(SCREEN_PIXELS - width) / 2);
    draw_message_bar(image, x, y, (int16_t)(width >> CELL_SHIFT));
    wr32(image + args, text);
    gprintf(image, (int16_t)(x + MESSAGE_TEXT_DX), (int16_t)(y + MESSAGE_TEXT_DY), be32(image + SCREEN_BACK_PTR), MESSAGE_FORMAT, args);
}

/* $170B0: the same at MESSAGE_Y */
void show_message(uint8_t *image, uint32_t text)
{
    show_message_at(image, text, MESSAGE_Y);
}

/* the banners' start: the cursor hidden, a VBL, the front screen copied to the back to draw on */
static void banner_backdrop(uint8_t *image)
{
    set_mouse_hidden(1);
    xbios_vsync(image);
    copy_32000_bytes(screen_front, screen_back);
}

/* $1704E: the current player's name as a banner, shown for up to BANNER_FRAMES VBLs or until a press */
void show_player_banner(uint8_t *image)
{
    banner_backdrop(image);
    show_message(image, PLAYER_NAMES + (uint32_t)((int32_t)(int16_t)be16(image + CURRENT_PLAYER) * PLAYER_NAME_BYTES));
    swap_screens();
    for (int16_t frames = 0; frames < BANNER_FRAMES; frames++) {
        xbios_vsync(image);
        uint16_t pressed;                             /* select_poll: each poll counted at poll_select_input's site, as a */
        if (!select_poll(&pressed) || pressed)   /* caller's scripted input (human_deploy's) counts the original's */
            return;
    }
}

/* $10580: "ROUND nn" with the turn number (two digits by divs, as the original: a quotient past 9 is no digit) */
void show_round_banner(uint8_t *image)
{
    banner_backdrop(image);
    int16_t turn = (int16_t)be16(image + TURN_NUMBER);
    image[ROUND_BANNER + ROUND_TENS] = (uint8_t)(turn / 10 + '0');
    image[ROUND_BANNER + ROUND_TENS + 1] = (uint8_t)(turn % 10 + '0');
    show_message(image, ROUND_BANNER);
    swap_screens();
}

/* show_message_wait's two waits on MOUSE_BUTTONS (the IKBD interrupt writes it), at the instructions re-reading it */
#define BUTTONS_UP_WAIT_PC  0x1ec86u
#define BUTTONS_DOWN_WAIT_PC 0x1ec8eu

/* $1EC4E: `text` as a banner until a mouse button is released and pressed again, then the cursor shown */
void show_message_wait(uint8_t *image, uint32_t text)
{
    banner_backdrop(image);
    show_message(image, text);
    swap_screens();
    if (!sched_wait8(image, MOUSE_BUTTONS, 0, BUTTONS_UP_WAIT_PC))
        return;
    uint16_t buttons;
    do
        if (!sched_poll16(image, MOUSE_BUTTONS, BUTTONS_DOWN_WAIT_PC, &buttons))
            return;
    while (!(buttons >> 8));                     /* MOUSE_BUTTONS is the word's high byte */
    set_mouse_hidden(0);
}
