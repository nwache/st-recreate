/* The 8x8 font renderer (src/text.c): draw_char and its stack-argument entry, the text colours. */
#ifndef FMP_TEXT_H
#define FMP_TEXT_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"
#include "gfx.h"

#define TEXT_OPAQUE         FMP_ADDR(0x2a608u)   /* text_opaque, for the image-model code */
#define TEXT_OPAQUE_ON      0xffff               /* ...as the original sets it */
#define TEXT_SHIFT_ENTRIES  8                    /* text_shifts: one per x & 7 */
extern int16_t text_opaque;                      /* $2A608: nonzero paints the paper colour behind the glyph too */
extern int16_t text_double_height;               /* $27292 (TEXT): 16 screen rows a glyph instead of 8 */
extern uint8_t text_ink_planes[PLANES];          /* $2728A (TEXT): each plane's byte for the glyph's set pixels */
extern uint8_t text_paper_planes[PLANES];        /* $2728E (TEXT): ...and for its clear ones (opaque text) */
extern const uint8_t text_shifts[TEXT_SHIFT_ENTRIES];   /* $272AA (TEXT): per x & 7, the glyph byte's left shift */
#define FIRST_GLYPH         0x20                 /* the font starts at ' '; a character at or below 0x1f is skipped */
#define CH_HIGH_BYTE        0xff00               /* ch's high byte, kept in the glyph index */
#define GLYPH_BYTES_SHIFT   3                    /* 8 bytes a glyph */
#define GLYPH_ROWS          8
#define TALL_GLYPH_ROWS     16
#define TALL_STAY           2                    /* double height: the row counter's bit 1 set keeps the glyph row */
#define ODD_BYTE            8                    /* x & 8: the glyph starts in a plane word's low byte */
#define SHIFT_MASK          63                   /* lsl.w takes its count mod 64 */
#define KEEP_BYTE           0xff00               /* opaque text: the plane word's byte the glyph leaves */

void draw_char(uint16_t ch, uint8_t *screen, const uint8_t *font, int16_t x, int16_t y);   /* $2702A (glue) */
uint32_t draw_char_at(int16_t x, int16_t y, uint8_t *screen, int16_t ch);              /* $26FCC */
void set_text_colours(int16_t ink, int16_t paper);                                     /* $26F7C */

/* ---- the drawers on draw_char_at ---- */
#define CHAR_PIXELS         8                    /* one character across */
#define CELL_SHIFT          3                    /* draw_text_cells: a column is CHAR_PIXELS wide */
#define TEXT_END            '.'                  /* the text drawers stop at a NUL or at this */
#define TWO_DIGIT_MAX       99
#define HEX_NUMBER_DY       12                   /* draw_hex_number: below the hex's top */
#define HEX_NUMBER_DX       12                   /* ...a single digit at +12, two at +8 and +16 */
#define HEX_NUMBER_X_MAX    300                  /* a single digit drawn while hex x is in -12 .. 299 */
#define HEX_NUMBER_X_MIN    (-12)
#define HEX_NUMBERS_X_MAX   296                  /* ...two while it is in -16 .. 295 */
#define HEX_NUMBERS_X_MIN   (-16)
#define PATH_COLS           FMP_ADDR(0x2ae68u)   /* path_cols / path_rows, for the image-model code */
#define PATH_ROWS           FMP_ADDR(0x2aea4u)
#define PATH_NUMBER_INK     1
#define PATH_NUMBER_PAPER   13
void draw_path_numbers(int16_t last);                                                 /* $146EE */
/* ---- gprintf: %o / %d / %l a word / word / long as 3 / 5 / 6 digits (leading zeros blanked, one kept), %s a
 * string, %Cn / %Fn the ink / paper colour (a hex digit), %I transparent, %N opaque, %D double height; any
 * other character after % (and % itself) is drawn ---- */
extern const uint8_t *gprintf_args;              /* $272A6 (TEXT): the next argument, stored back after each */
#define DIGIT_BUFFER_BYTES  10                   /* digit_buffer: up to gprintf_args */
extern char digit_buffer[DIGIT_BUFFER_BYTES];    /* $2729C (TEXT): a number directive's digits, NUL-ended */
#define WORD3_FIRST_POWER   100u
#define WORD5_FIRST_POWER   10000u
#define LONG6_FIRST_POWER   100000u
#define HEX_LETTER_GAP      7                    /* 'A' - '0' - 10: parse_hex_digit's step from '9' to 'A' */
#define HEX_DIGIT_MAX       10                   /* ...taken only past this (so ':' reads as 10) */
#define COLOUR_BITS         0xf
uint32_t gprintf(int16_t x, int16_t y, uint8_t *screen, const char *format, const void *args);   /* $26D66 */
uint32_t emit_decimal_digit(uint32_t value, uint32_t power, char *out);                 /* $26F6C (glue) */
uint32_t parse_hex_digit(const char *at);                                               /* $26E9C (glue) */
void gprintf_string(const char *text, uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y);   /* $26F54 (glue) */
void gprintf_word3(uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y);       /* $26ED0 (glue) */
void gprintf_word5(uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y);       /* $26EEA (glue) */
void gprintf_long6(uint8_t *screen, const uint8_t *font, uint32_t x, int16_t y);       /* $26EAE (glue) */
#define PLANE_MASK_SET      0xffff               /* colour_to_plane_masks: a plane's word when the colour has its bit */
void colour_to_plane_masks(uint32_t colour, uint32_t *masks);                          /* $26FF8 (glue) */
#define GPRINTF_LONG_ARG    4                    /* a caller's varargs: one long */
#define TITLE_X0            0x20                 /* draw_file_title: the selector's title bar */
#define TITLE_Y0            0x0c
#define TITLE_X1            0xb0
#define TITLE_Y1            0x16
#define TITLE_COLOUR        4
#define TITLE_WIDTH         0x90
void draw_file_title(const char *name);                                                /* $1E362 */
#define UNNAMED_FILE_LENGTH 7                    /* "sansnom", the name of a file with none */
#define EXTENSION_DOT       '.'
char *strip_extension(const char *name, const char *extension);                        /* $1E3D6 */
#define FILE_LIST_ROWS      4                    /* draw_file_list_page: four rows, 8 px apart */
#define FILE_LIST_ROW_STEP  8
#define FILE_NAME_BYTES     13                   /* the names' stride: 8.3 and its NUL */
extern char stripped_name[FILE_NAME_BYTES];      /* $2A8D0: strip_extension's result */
#define FILE_LIST_INK       10
#define FILE_LIST_PAPER     4
void draw_file_list_page(int16_t col, int16_t y, int16_t first, int16_t last, char *names);   /* $1E4E8 */
#define MESSAGE_FORMAT      "%I%CA%s"            /* the original's at $17130, in TEXT: transparent, ink 10 */
#define MESSAGE_PADDING     4                    /* show_message_at: the bar is the text and 4 characters wide */
#define SCREEN_PIXELS       320
#define MESSAGE_TEXT_DX     16                   /* the text from the bar's left end, and down from its top */
#define MESSAGE_TEXT_DY     0x15
#define MESSAGE_Y           0x50                 /* show_message's row */
void draw_blank_field(int16_t col, int16_t y, int16_t ink, int16_t paper, const char *text);   /* $1EA5C */
#define KEY_ASCII_CODES     120                  /* key_ascii: up to the selector's rectangle template */
extern const uint8_t key_ascii[KEY_ASCII_CODES];   /* $29D54: per scancode, its character in the keyboard's layout */
#define SCANCODE_ESC        0x01
#define FIELD_DOT           '.'                  /* input_text_field: an empty cell, and the cursor on one */
#define FIELD_CURSOR_INK    4                    /* ...the cursor cell, the field's colours swapped */
#define FIELD_CURSOR_PAPER  10
int16_t input_text_field(char *buffer, int16_t col, int16_t y, int16_t max_len);       /* $1EAAE */
char *begin_file_dialog(void);
int16_t choose_emblem_file(void);                                                      /* $1E28A */
#define SELECTOR_RECTS      8                    /* the selector's buttons, the table ended by a RECT_NONE id */
#define SELECTOR_FIELD_LEN  8                    /* the name typed in save mode */
extern char selector_typed_name[SELECTOR_FIELD_LEN + 1];   /* $2A924: input_text_field's buffer there */
extern uint8_t *dir_sprites;                     /* $2AD4A: dir.spr's bank (game_main loads it; DIR_SPRITES) */
extern uint8_t *emblem_file_buffer;              /* $2BAE8: player_setup_screen's block for an emblem file */
char *file_selector(int16_t col8, int16_t y, char *names, int16_t mode, const char *extension, const char *default_name,
                    int16_t attr, const char *pattern);                                /* $1E55E */
void show_message_at(const char *text, int16_t y);                                     /* $170C4 */
void show_message(const char *text);                                                   /* $170B0 */
#define BANNER_FRAMES       50                   /* show_player_banner: a second of VBLs at most */
extern char round_banner[];                      /* $29776: "ROUND 00" */
#define ROUND_TENS          6                    /* ...its two digits */
void show_player_banner(void);                                                         /* $1704E */
void show_round_banner(void);                                                          /* $10580 */
void show_message_wait(const char *text);                                              /* $1EC4E */
/* ---- draw_score_row: the end-of-game table, a row per player ---- */
#define SCORE_BAR_X         0x10                 /* the row's message bar, 0x12 characters */
#define SCORE_BAR_WIDTH     0x12
#define SCORE_EMBLEM_X      0x1b                 /* the player's emblem (sprite player - 1), 9 px down */
#define SCORE_ICON_DY       9
#define SCORE_ASTRONEF_X    0x74                 /* SCORE_ASTRONEF_SPRITES' first sprite */
#define SCORE_ASTRONEF_SPRITES FMP_ADDR(0x2b1b8u)   /* score_astronef_sprites, for the image-model code */
#define SCORE_COUNTS_X      0x3e                 /* the ore item and a tank (sprite 1) left of the counts */
#define SCORE_TANK_SPRITE   1
#define SCORE_TANK_DY       16
#define SCORE_COUNT_X       0x5a                 /* units at +0x1e, ore at +0x0f */
#define SCORE_UNITS_DY      0x1e
#define SCORE_ORE_DY        0x0f
#define SCORE_TOTAL_X       0x7d                 /* the total's last two digits, its hundreds 8 px left */
#define SCORE_HUNDREDS_X    0x75
#define SCORE_TOTAL_DY      0x16
#define SCORE_SWATCH_DY     10                   /* a swatch per astronef it holds, 8 px apart */
#define SCORE_SWATCH_ROWS   5
#define SCORE_SWATCH_STEP   8
void draw_score_row(int16_t player, int16_t y, int16_t units, int16_t ore);            /* $25C6A */
void draw_two_digits(int16_t x, int16_t y, int16_t value);                             /* $25DFC */
void draw_turn_number(int16_t x, int16_t y);                                           /* $15CF2 */
void draw_hex_number(int16_t number, int16_t col, int16_t row);                        /* $14742 */
void draw_text_cells(int16_t col, int16_t y, int16_t ink, int16_t paper, const char *text);   /* $1E9B2 */
void draw_text_transparent(int16_t x, int16_t y, int16_t colour, const char *text);    /* $1EA0A */

#endif
