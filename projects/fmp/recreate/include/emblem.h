/* The emblem editor (EMBLEMES.TOS), rebuilt to run inside FULL.PRG (STATUS.md, "The emblem editor in FULL.PRG").
 * Its C is verified spliced into EMBLEMES.TOS (atari/splice/target.py's EMBLEMES profile, emblemes/catalog.py); its
 * own globals are pinned there with EMB_AT (include/fmp_at.h). Addresses below are EMBLEMES.TOS's
 * (../emblemes/names.txt). */
#ifndef FMP_EMBLEM_H
#define FMP_EMBLEM_H

#include <stdint.h>
#include "menu.h"                               /* RECT_ENTRY_WORDS: editor_buttons*/

#define EMBLEM_UNDO_BYTES   0x202                /* the bank's offset word and its one sprite: what undo copies */
#define GRID_CELL_SPAN      3                    /* a zoomed cell's far corner from its near one */
#define GRID_CELL_PITCH     5                    /* ...and from the next cell's, across and down */
#define GRID_COLUMNS        21                   /* the emblem: 21 pixels wide */
#define GRID_ROWS           25                   /* ...25 high */
#define EMBLEM_LEFT         6                    /* its first column in the sprite */
#define EMBLEM_TOP          3                    /* ...and row */

/* An emblem sprite (pak_entry's): its width in 16-pixel groups, its height, then rows of groups, each group four
 * plane words (8 bytes) */
#define SPRITE_PIXELS       2                    /* the pixels after the width and height bytes */
#define GROUP_SHIFT         4                    /* x >> 4: the 16-pixel group */
#define GROUP_BYTES_SHIFT   3                    /* a group's four plane words: 8 bytes */
#define PIXEL_IN_GROUP      0xf
#define SPRITE_PLANES       4
#define PIXEL_MASKS         16
extern const uint16_t pixel_bit_masks[PIXEL_MASKS];   /* $14D30: 0x8000 >> n, a pixel's bit in its plane word */

/* flood_fill_emblem's bounds, both included. The original's reach one column and one row past the grid, so a fill
 * coloured pixels the grid never shows but the game's emblem does (STATUS.md, "Known bugs fixed", 9): the release
 * stops at the grid's last column and row, the pinned builds keep the original's */
#define FILL_X_MIN          EMBLEM_LEFT
#define FILL_Y_MIN          EMBLEM_TOP
#ifdef FMP_PINNED
#define FILL_X_MAX          (EMBLEM_LEFT + GRID_COLUMNS)
#define FILL_Y_MAX          (EMBLEM_TOP + GRID_ROWS)
#else
#define FILL_X_MAX          (EMBLEM_LEFT + GRID_COLUMNS - 1)
#define FILL_Y_MAX          (EMBLEM_TOP + GRID_ROWS - 1)
#endif

/* flood_fill's frame IN THE PINNED BUILDS, as the original lays it out below a5 (link -0xce), in words from its bottom: the seeds' rows
 * (index n at word n), their columns (at word 50 + n), then the seed count and the span's two ends (Ghidra's
 * local_a / local_8 / local_6 are -6 / -4 / -2). The seed arrays are never bound-checked: seed 50's column lands on
 * the count, so the push stores its row at the column's index, and the fill carries on from that count, skipping or
 * repeating seeds -- the C keeps the same words, so it does what the original does. Within the editor's bounds a
 * column is at most FILL_X_MAX, so the count never climbs past 50 again: seeds 51 and 52 (on the span's ends) and
 * 53 on (the saved frame pointer, a crash on return) are out of reach. flood_fill takes its bounds as arguments, so
 * the C still refuses a store past the frame (the fill stops there) where the original would write on. The release's
 * frame, below, has room for every seed: none of this happens there */
#ifdef FMP_PINNED
#define FILL_FRAME_WORDS    103                  /* 0xce bytes */
#define FILL_SEED_ROWS      0
#define FILL_SEED_COLUMNS   50
#define FILL_SEED_COUNT     100                  /* -0x6(a5) */
#define FILL_SPAN_LEFT      101                  /* -0x4(a5) */
#define FILL_SPAN_RIGHT     102                  /* -0x2(a5) */
#define FILL_SEEDS_IN_FRAME 52                   /* the last seed whose column still lies in the frame */
#else
/* THE RELEASE'S (STATUS.md, "Known bugs fixed", 10): the same layout with room for a seed per grid pixel twice over --
 * twice the grid's pixels, far past what a fill reaches (a reviewer's search of 20,000 random grids and hill-climbed
 * wall patterns peaked at 122 seeds), so the overflow above does not happen; the guard stays (a full list stops the
 * fill) */
#define FILL_SEEDS          (2 * GRID_COLUMNS * GRID_ROWS + 1)
#define FILL_SEED_ROWS      0
#define FILL_SEED_COLUMNS   FILL_SEEDS
#define FILL_SEED_COUNT     (2 * FILL_SEEDS)
#define FILL_SPAN_LEFT      (FILL_SEED_COUNT + 1)
#define FILL_SPAN_RIGHT     (FILL_SEED_COUNT + 2)
#define FILL_FRAME_WORDS    (FILL_SEED_COUNT + 3)
#define FILL_SEEDS_IN_FRAME (FILL_SEEDS - 1)    /* index 0 is never used: a push counts first */
#endif

extern uint8_t *editor_screen;                   /* $15716: screen_front when the editor starts: the one it shows */
extern uint8_t *spare_screen;                    /* $1571A: screen_back then: its copy behind a dialog, and
                                                  * the release's flood_fill's seeds: nothing in it outlives a command */
extern uint8_t *emblem_bank;                     /* $1571E: the emblem being edited, a 600-byte sprite bank */
extern uint8_t *undo_bank;                       /* $15722: its copy for undo */

void save_undo(void);                                                                   /* $10906 */
void restore_undo(void);                                                                /* $10924 */
void draw_grid_cell(int16_t x, int16_t y, int16_t colour);                              /* $10942 */
void set_emblem_pixel(uint8_t *sprite, int16_t x, int16_t y, int16_t colour);           /* $109D2 */
uint16_t get_emblem_pixel(const uint8_t *sprite, int16_t x, int16_t y);                 /* $10A6C */
void plot_emblem_pixel(int16_t x, int16_t y, int16_t colour);                           /* $10970 */
void fill_emblem_span(uint8_t *sprite, int16_t x0, int16_t x1, int16_t y, int16_t colour);  /* $10CDC */
void fill_emblem(int16_t colour);                                                       /* $10858 */
void draw_zoom_grid(int16_t x, int16_t y);                                              /* $1089C */
void flood_fill(uint8_t *sprite, int16_t x, int16_t y, int16_t x_min, int16_t y_min, int16_t x_max, int16_t y_max,
                int16_t colour);                                                        /* $10AE6 */
void flood_fill_emblem(int16_t x, int16_t y, int16_t colour);                           /* $10998 */

/* prompt_insert_disk's waits: where the original re-reads each byte (the scheduled polls' sites, EMB_SITE) */
#define PROMPT_RELEASE_BUTTONS_PC 0x1139cu       /* until no button... */
#define PROMPT_RELEASE_KEY_PC     0x113a2u       /* ...and no key */
#define PROMPT_PRESS_BUTTONS_PC   0x113aau       /* then until a button... */
#define PROMPT_PRESS_KEY_PC       0x113b0u       /* ...or a key */
#define PROMPT_WHILE_ABSENT       0              /* prompt_insert_disk's prompt_while: shown while the game disk is out */
#define PROMPT_WHILE_PRESENT      1              /* ...while it is in (a save goes on another disk) */
void save_editor_screen(void);                                                          /* $10ED4 */
void restore_editor_screen(void);                                                       /* $10EEC */
int editor_prompt_insert_disk(const char *text, int16_t prompt_while);                         /* $1136A */
int editor_prompt_game_disk(void);                                                             /* $1150A */
int editor_prompt_save_disk(void);                                                             /* $11340 */
int16_t quit_confirmed(void);                                                           /* $10FB4 */

/* THE PATCHED PLOT. The original's set_plot_colour copies a colour's four bit instructions (bset / bclr d1 on each
 * plane's byte: PLOT_PATCH_BYTES) from plot_colour_code over plot_pixel_patched's own, which then runs them. The C
 * keeps those 14 bytes where the original does (plot_pixel_bits: in the editor's splice the original's dead code there)
 * and plot_pixel_patched reads each plane's set or clear from them, so both write and read what the original's do */
#define PLOT_PATCH_BYTES    14                   /* a word, then three longs: four instructions */
#define PLOT_COLOUR_ROW     16                   /* plot_colour_code: a colour's patch, padded with a nop */
#define PLOT_COLOURS        16
#define PLOT_TABLE_BYTES    (PLOT_COLOUR_ROW * (PLOT_COLOURS - 1) + PLOT_PATCH_BYTES)   /* the last row unpadded */
#define PLOT_BSET_BIT       0x40                 /* in each instruction's opcode: bset 0x03c0.., bclr 0x0380.. */
#define SCREEN_ROW_BYTES    160
#define PIXEL_IN_BYTE       7
#define PIXEL_ODD_BYTE      8                    /* x & 8: the plane word's low byte */
extern uint8_t plot_pixel_bits[PLOT_PATCH_BYTES];                                       /* $144E4 */
extern const uint8_t plot_colour_code[PLOT_TABLE_BYTES];                                /* $144F4 */
void set_plot_colour(int16_t colour);                                                   /* $14498 */
void plot_pixel_patched(int16_t x, int16_t y);                                          /* $144B6 */

/* the files: Fsfirst's DTA, the length at d_length (two words) */
#define DTA_LENGTH_HIGH     0x1a
#define DTA_LENGTH_LOW      0x1c
#define FILE_NOT_FOUND      (-1)
extern uint8_t *file_dta;                                                               /* $1575C */
int32_t file_size(const char *name);                                                    /* $14880 */
int32_t load_whole_file(const char *name);                                              /* $11F42 */
int32_t save_whole_file(const char *name, const void *buffer, uint32_t length);         /* $11262 */

/* the *.EMB files: the emblem (EMBLEM_UNDO_BYTES), then its name as typed (input_text_field, at most 16 characters) */
#define EMBLEM_NAME_BYTES   0x20
#define EMBLEM_SAVE_BYTES   (EMBLEM_UNDO_BYTES + EMBLEM_NAME_BYTES)   /* 0x222: what save_emblem writes */
#define EDITOR_DIALOG_COL8  5                    /* file_selector's window: cell column, row */
#define EDITOR_DIALOG_Y     0x18
#define EMBLEM_FILE_FAILED  (-1)                 /* load_emblem / save_emblem: the read or the write failed */
extern char emblem_name[EMBLEM_NAME_BYTES];                                             /* $15610 */
int16_t load_emblem(void);                                                              /* $10D26 */
int16_t save_emblem(void);                                                              /* $10DE6 */

/* editor_loop. editor_buttons ($14CA4): find_rect_at's table, {id, x_min, x_max, y_min, y_max}, an entry per command
 * in id order (editor_loop reaches a command's entry by its id), RECT_NONE ended */
enum { EDITOR_QUIT, EDITOR_LOAD, EDITOR_SAVE, EDITOR_PALETTE, EDITOR_FILL_TOOL, EDITOR_PEN, EDITOR_GRID, EDITOR_COPY_STOCK,
       EDITOR_UNDO, EDITOR_PREVIOUS_STOCK, EDITOR_NEXT_STOCK, EDITOR_CLEAR, EDITOR_NAME, EDITOR_COMMANDS };
#define EDITOR_BUTTON_ENTRIES (EDITOR_COMMANDS + 1)
#define FUNCTION_KEYS       10                   /* F1..F10 */
#define EDITOR_LEFT_BUTTON  2                    /* mouse_buttons with the left button down */
#define EDITOR_START_COLOUR 5
#define PALETTE_SWATCH      16                   /* the palette's swatches: 16 pixels square, 5 to a row */
#define PALETTE_COLUMNS     5
#define PALETTE_LAST        15
#define STOCK_EMBLEMS       12                   /* emblemes.spr's emblems (F1 / F2) */
#define EMBLEM_VIEW_X0      0xee                 /* the emblem at actual size, its sprite's corner... */
#define EMBLEM_VIEW_Y0      0x3a
#define EMBLEM_VIEW_X1      0x10d                /* ...and the view's far corner */
#define EMBLEM_VIEW_Y1      0x58
#define STOCK_VIEW_X0       0xee                 /* the stock emblem shown */
#define STOCK_VIEW_Y0       0x14
#define STOCK_VIEW_X1       0x10d
#define STOCK_VIEW_Y1       0x32
#define BUTTON_FRAME_Y0     0xa9                 /* the tool buttons' frames: load, fill, pen, save */
#define BUTTON_FRAME_Y1     0xbe
#define BUTTON_FRAME_WIDTH  0x17
#define LOAD_FRAME_X        0x40
#define FILL_FRAME_X        0x58
#define PEN_FRAME_X         0x70
#define SAVE_FRAME_X        0xa0
#define BUTTON_ON           0xb                  /* the frame's colour, picked */
#define BUTTON_OFF          0xa
#define NAME_FIELD_X0       0x40                 /* the name field */
#define NAME_FIELD_Y0       0x9a
#define NAME_FIELD_X1       0xc0
#define NAME_FIELD_Y1       0xa3
#define NAME_FIELD_WIDTH    0x90                 /* what the name is centred in, from NAME_FIELD_X0 */
#define NAME_FIELD_PAPER    4
#define NAME_FIELD_INK      10
#define NAME_TEXT_Y         0x9c
#define NAME_FIELD_COL8     8                    /* input_text_field's cell column */
#define EMBLEM_NAME_LENGTH  0x10                 /* ...and its most characters */
#define EDITOR_PASS_PC      0x1007eu             /* the loop's read of mouse_x: once a pass (a scheduled poll's site) */
#define PEN_DRAG_PC         0x1049au             /* the pen's drag: its read of mouse_buttons */
extern const int16_t editor_buttons[EDITOR_BUTTON_ENTRIES][RECT_ENTRY_WORDS];             /* $14CA4 */
extern int16_t fill_tool;                        /* $15714: the grid fills (1) or draws with the pen (0) */
extern int16_t stock_emblem_index;               /* $1572E: the stock emblem shown, 0..STOCK_EMBLEMS - 1 */
void editor_loop(void);                                                                 /* $1002A */

/* the editor in FULL.PRG (the release build's menu) */
#define EDITOR_PAK_ENTRIES  10                   /* load_pak_resource's entry table: main's frame holds 10 longs (0x28) */
#define EDITOR_BANK_BYTES   0x258                /* emblem_bank and undo_bank: 600-byte blocks */
/* a new emblem bank, as main lays it out in the cleared block: a one-entry sprite bank */
#define BANK_FIRST_OFFSET_LOW 3                  /* its first long, the sprite's offset: main writes only its low byte */
#define BANK_FIRST_SPRITE   4                    /* ...the sprite itself, right after it (misc.h: its header bytes) */
#define NEW_EMBLEM_ROWS     0x20                 /* main's header height; the stock emblem copied in next makes it 31 */
#define DEGAS_PALETTE       2                    /* fmpalet's picture, a Degas file: its palette after the resolution word */
#define DEGAS_PIXELS        0x22                 /* its 32000 bytes of pixels after the palette's 16 words */
void emblem_editor(void);

#endif
