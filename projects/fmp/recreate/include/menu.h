/* Menu helpers (src/menu.c). */
#ifndef FMP_MENU_H
#define FMP_MENU_H

#include <stdint.h>

#include "addrs.h"

/* A hit-rectangle table: 10-byte entries {id, x_min, x_max, y_min, y_max} (signed words), ended by an
 * entry whose id is negative. */
#define RECT_ENTRY_BYTES  10
#define RECT_ID           0
#define RECT_X_MIN        2
#define RECT_X_MAX        4
#define RECT_Y_MIN        6
#define RECT_Y_MAX        8
#define RECT_NONE         (-1)
enum { RECT_ID_WORD, RECT_X_MIN_WORD, RECT_X_MAX_WORD, RECT_Y_MIN_WORD, RECT_Y_MAX_WORD, RECT_ENTRY_WORDS };   /* ...as words */

/* find_rect_at $171FE: the id of the first entry of `table` containing (x, y), or RECT_NONE. */
int16_t find_rect_at(const uint8_t *image, int16_t x, int16_t y, uint32_t table);
#define MENU_FLASH_WIDTH    31                   /* flash_menu_button: the outline from the button's top left */
#define MENU_FLASH_HEIGHT   30
#define MENU_FLASH_COLOUR   11
void flash_menu_button(uint8_t *image, int16_t button);                                /* $11B9A */

/* fixup_font_glyphs $115E0: clears bit 4 of every row of the A-Z and 0-9 glyphs of the 8x8 font (T loses row 1,
 * Z and 1 row 5, I nothing instead). */
#define TEXT_FONT_PTR       FMP_ADDR(0x2a604u)
#define FONT_FIRST_CHAR     0x20
#define GLYPH_ROWS          8
#define GLYPH_SHIFT         3                    /* 8 bytes (rows) per glyph */
#define FONT_LAST_CHAR      0xff                 /* fixup_font_glyphs walks 0..0xfe */
#define GLYPH_ROW_T_GAP     1                    /* the row T loses (thins the bar) */
#define GLYPH_ROW_Z1_GAP    5                    /* ...and Z and 1 */
#define GLYPH_BIT           0x10
void fixup_font_glyphs(uint8_t *image);

#define PAK_SCREEN_BUFFER   FMP_ADDR(0x2ab4cu)   /* pointer: where a full-screen .PAK is unpacked */
#define PAK_SCREEN_LOAD     2000                 /* show_pak_screen: the file read this far into the back screen */
#define PAK_FILE_HEADER     8                    /* ...past its packed / unpacked sizes */
#define PAK_SCREEN_PALETTE  8                    /* the DEGAS PI1's palette, past the container's 6-byte header */
#define PAK_SCREEN_PIXELS   0x28                 /* ...and its pixels */
void unpack_pak_screen(uint8_t *image, uint32_t name);
void show_pak_screen(uint8_t *image, uint32_t name);                                   /* $118A8 */
#define MAIN_MENU_PAK       FMP_ADDR(0x1189cu)   /* "ecran1.pak", in TEXT */
#define MAIN_MENU_BUTTON_SPRITES 5               /* draw_main_menu: the first five rectangles' sprites... */
#define KEYBOARD_SPRITE_FIRST 5                  /* ...and on the sixth, sprite 5 + KEYBOARD_REMAP (the layout) */
#define KEYBOARD_REMAP      FMP_ADDR(0x2a18eu)   /* byte: the keyboard layout in use */
#define KEYTBL_KEEP         0xffffffffu          /* Keytbl's -1: leave that table as it is */
#define AZERTY_PROBE_SCANCODE 0x10               /* the key Q sits on in QWERTY, A in AZERTY */
#define AZERTY_PROBE_CHAR   'a'
void detect_keyboard_layout(uint8_t *image);                                           /* $11C34 */
#define MENU_SPRITES        FMP_ADDR(0x2ae4cu)   /* pointer: the main menu's sprite bank */
void draw_main_menu(uint8_t *image);                                                   /* $11828 */
#define CREDITS_PAK         FMP_ADDR(0x1191eu)   /* "credits.pak", in TEXT */
void show_credits(uint8_t *image);                                                     /* $11902 */
void play_intro_sequence(uint8_t *image);                                              /* $11960 */
int32_t set_trap6_vector(uint8_t *image);                                              /* $11C1C */
#define EMBLEMES_TOS        FMP_ADDR(0x11952u)   /* "emblemes.tos", in TEXT: the emblem editor, a program of its own */
#define PEXEC_EMPTY_ENV     FMP_ADDR(0x28ef4u)   /* a NUL in DATA: the child's environment, empty */
#define PEXEC_EMPTY_CMDLINE FMP_ADDR(0x28ef5u)   /* a NUL in DATA: the child's command line, its length byte 0 */
int32_t run_emblemes(uint8_t *image);                                                  /* $1192A */
#define MENU_ICONS_PAK      FMP_ADDR(0x11822u)   /* "icone", in TEXT (load_pak_resource adds .PAK): the menu's sprites */
#define MENU_PAK_ENTRIES_BYTES 0x28              /* main_menu's frame table load_pak_resource fills: ten entry pointers */
#define INTRO_CHOSEN        FMP_ADDR(0x2ab54u)   /* word: 1 when the game was started through the intro (choice 0); only written */
#define LOADING_SAVED_GAME  FMP_ADDR(0x295f2u)   /* word: 1 when the game starts from a saved game (choice 4) */
#define MENU_INTRO_GAME     0                    /* the main menu's six choices: the buttons' ids, F1-F6, keypad 1-6 */
#define MENU_NEW_GAME       1
#define MENU_CREDITS        2
#define MENU_EMBLEMS        3
#define MENU_LOAD_GAME      4
#define MENU_LAYOUT         5
#define MENU_CHOICES        6
#define SCANCODE_F1         0x3b                 /* F1-F6: choices 0-5 */
#define SCANCODE_KEYPAD_4   0x6a                 /* keypad 4-6: choices 3-5 ... */
#define SCANCODE_KEYPAD_1   0x6d                 /* ... keypad 1-3: choices 0-2 */
#define KEYPAD_ROW_KEYS     3
void main_menu(uint8_t *image);                                                        /* $1165A */
#define TRAP6_VECTOR        0x26                 /* the TRAP #6 exception vector: a slot no program uses, the flag parked there */
#define INTRO_SAMPLE_NAME   FMP_ADDR(0x11b62u)   /* "maree3.son", in TEXT */
#define INTRO_TITLE_PAK     FMP_ADDR(0x11b6du)   /* "pondeuse": the title sprites that rise first */
#define INTRO_LOOP_PAK      FMP_ADDR(0x11b76u)   /* "generic": the sprite that scrolls over the menu until a press */
#define INTRO_PICTURE_OFFSET 0x28                /* the menu picture in the full-screen buffer, past its header */
#define INTRO_SAMPLE_LENGTH 0x13ae               /* the sample: bytes played, rate, one pass, nine repeats ... */
#define INTRO_SAMPLE_RATE   0xfa
#define INTRO_SAMPLE_REPEATS 9
#define INTRO_SAMPLE_PITCH_STEP (-10)            /* ... its pitch falling by 10 each repeat (play_sample) */
#define INTRO_TITLE_CLIP_Y  0xaa                 /* the title rises behind this row ... */
#define INTRO_TITLE_X       0x20
#define INTRO_TITLE_FROM_Y  300                  /* ... from below the screen to this row */
#define INTRO_TITLE_TO_Y    0x99
#define INTRO_TITLE_BASE_Y  0xa9                 /* its second sprite, the stand, fixed here */
#define INTRO_SCREEN_CLIP_Y 0xc7                 /* the whole screen's last row, the clip back to full */
#define INTRO_LOOP_CLIP_Y   0x9a                 /* the loop's sprite drawn from this row down */
#define INTRO_LOOP_X        0x60
#define INTRO_LOOP_FROM     400                  /* the loop's position, in half rows, counted down ... */
#define INTRO_LOOP_TO       (-100)               /* ... to here, then a 2 s pause and round again */
#define INTRO_LOOP_BASE_Y   0xc7                 /* its second sprite fixed here */
#define INTRO_BAND_OFFSET   0x6040               /* the band of the screen the loop redraws: its first byte ... */
#define INTRO_BAND_BLOCKS   0x2d                 /* ... and its 160-byte rows */
#define INTRO_ENTRIES_BYTES 40                   /* the frame array load_pak_resource fills with entry pointers */
#define INTRO_SAMPLE_WAIT_PC 0x11a54u            /* the wait for the sample's end, at the original's re-read of SAMPLE_PLAYING */

#endif
