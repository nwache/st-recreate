/* Small helpers from the overview, disk, platform and setup modules (src/overview.c, disk.c, platform.c,
 * setup.c, game.c). */
#ifndef FMP_MISC_H
#define FMP_MISC_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"
#include "menu.h"

#define TIDE_NORMAL         0
#define TIDE_LOW            1                    /* (most readers take any other value as high) */
#define TIDE_HIGH           2                    /* (play_turn switches on exactly 0, 1, 2) */
#define SETTINGS_ENTRIES    32
#define SETTINGS_ENTRY_WORDS 2                   /* an entry: the default, a pad word */
extern const uint16_t settings_defaults[SETTINGS_ENTRIES][SETTINGS_ENTRY_WORDS];   /* $162BC, in TEXT */
#define SETTINGS_FIELDS_PER_ENTRY 4             /* one word per flag bit 0..3 */
#define SPRITE_EXTRA_WORDS  2                    /* copy_sprite copies width x height x 4 words and 2 more */

#define SCANCODE_RETURN     0x1c
#define SCANCODE_ENTER      0x72
#define SCANCODE_TAB        0x0f
extern int16_t board_scroll_x, board_scroll_y;   /* $2AB52, $2AB50: the board view's screen origin */
extern int16_t scroll_rows, scroll_cols;         /* $2AEE8, $2AEE6: -1 / 0 / +1, the view scroll edge_scroll asks for */
extern int16_t edge_scroll_delay;                /* $29060: polls the mouse has spent at an edge */
#define EDGE_SCROLL_WAIT    4                    /* scrolling starts after this many polls */
#define EDGE_RIGHT          0x13d                /* x past this (relative to the board) is the right edge */
#define EDGE_BOTTOM         0xc5
#define EDGE_NEAR           2                    /* x or y below this is the left / top edge */

uint32_t poll_select_input(void);                                                       /* $194E6 */
void wait_select_released(void);                                                        /* $1951E */
void wait_for_press(void);                                                              /* $1952E */
#define TIMER_C_VECTOR      0x114u               /* the MFP Timer C interrupt's vector (absolute) */
/* the stubs FMP_ENTRY names in the release build (include/addrs.h) */
FMP_ENTRY_DECLARE(timer_c_handler);
FMP_ENTRY_DECLARE(install_timer_c_sv);
FMP_ENTRY_DECLARE(remove_timer_c_sv);
FMP_ENTRY_DECLARE(timer_c_etv_shim);
FMP_ENTRY_DECLARE(disable_keyclick_sv);
FMP_ENTRY_DECLARE(pack_bytes);
FMP_ENTRY_DECLARE(unpack_bytes);
FMP_ENTRY_DECLARE(gemdos_fcreate);
FMP_ENTRY_DECLARE(gemdos_fopen);
FMP_ENTRY_DECLARE(gemdos_fread);
FMP_ENTRY_DECLARE(gemdos_fwrite);
#define TIMER_C_HANDLER     FMP_ENTRY(0x1955cu, timer_c_handler)   /* the game's Timer C routine (asm) */
extern uint32_t saved_timer_c_vector;            /* $2B1A2: the vector it replaced */
void install_timer_c_sv(void);                                                          /* $19600 */
void remove_timer_c_sv(void);                                                           /* $19616 */
#define INSTALL_TIMER_C_SV  FMP_ENTRY(0x19600u, install_timer_c_sv)   /* the two routines' entries, for Supexec */
#define REMOVE_TIMER_C_SV   FMP_ENTRY(0x19616u, remove_timer_c_sv)
void install_timer_c(void);                                                             /* $194BE */
void remove_timer_c(void);                                                              /* $194D2 */
#define TIMER_C_ETV_SHIM    FMP_ENTRY(0x2649eu, timer_c_etv_shim)   /* timer_c_etv_shim: calls etv_timer as TOS's own Timer C does (asm) */
extern uint32_t saved_timer_c_etv;               /* $2A156: the vector it replaced */
#define MFP_GPIP            0xfffa01u            /* the MFP's general-purpose inputs (ikbd.h: GPIP_ACIA_IRQ) */
#define CURSOR_OFF_BYTES    4                    /* cursor_off_sequence: ESC f, its NUL and a pad byte */
extern const char cursor_off_sequence[CURSOR_OFF_BYTES];   /* $2905C (platform.c) */
void hide_text_cursor(void);                                                            /* $192D4 */
void install_timer_c_etv_sv(void);                                                      /* $2648C */
void timer_c_etv_shim(void);                                                            /* $2649E (IRQ) */
#define ETV_TIMER           0x400u               /* TOS's etv_timer: the routine the Timer C interrupt calls (absolute) */
#define TIMR_MS             0x442u               /* TOS's _timr_ms: the Timer C period in ms, its argument (absolute) */
#define MFP_ISRB            0xfffa11u            /* the MFP's in-service register B ... */
#define ISRB_TIMER_C        5                    /* ... Timer C's bit, cleared to end the interrupt */
void remove_timer_c_etv_sv(void);                                                       /* $264BA */
int select_poll(uint16_t *pressed);   /* poll_select_input as a scheduled-write wait's iteration */
#define CONTERM             0x484u               /* TOS system variable (absolute, outside the program) */
#define CONTERM_KEYCLICK    0x01
#define INPUT_BUTTONS_WAIT_PC 0x1954au           /* wait_input_released's two reads (scheduled-write wait sites) */
#define INPUT_KEY_WAIT_PC   0x19550u
void wait_input_released(void);                                                         /* $19546 */
int select_released_polled(void);   /* wait_select_released as scheduled-write polls */
int key_released_polled(uint32_t site);   /* last_key re-read at `site` until the key is released */
int input_released_polled(void);   /* ...as scheduled-write polls of its two reads */
void disable_keyclick_sv(void);                                                         /* $192EC */
#define DISABLE_KEYCLICK_SV FMP_ENTRY(0x192ecu, disable_keyclick_sv)   /* its entry, as main hands it to Supexec */
int16_t edge_scroll(int16_t x, int16_t y);                                             /* $1937E */
void tide_colours(void);                                                                /* $1B90E */
#define AI_GRAPH_SLOTS_BYTES 0x29a0              /* computer_view_update: each class's neighbour slots, from the back screen */
void computer_view_update(void);                                                        /* $1ECA4 */
void carve_graph_slots(uint8_t **pointers, uint8_t *slots);                             /* in $1ECA4 and $1ECF4 */
uint8_t *pack_bytes(const uint8_t *var, uint8_t *cursor, int16_t size);                 /* $1D644 */
uint8_t *unpack_bytes(uint8_t *var, uint8_t *cursor, int16_t size);                    /* $1D66C */

/* ---- the saved game: walk_game_state's variables, in its order ---- */
#define PACK_BYTES_ENTRY    FMP_ENTRY(0x1d644u, pack_bytes)   /* walk_game_state's two movers, as their callers pass them */
#define UNPACK_BYTES_ENTRY  FMP_ENTRY(0x1d66cu, unpack_bytes)
#define OWNED_SLOTS_STRIDE  10
#define UNIT_TABLE_SAVE_BYTES 0x640              /* 100 records: the table as allocated, past its 85 */
#define AI_COMMANDS_BYTES   0x100                /* each player's command list buffer */
#define GEMDOS_FCREATE_ENTRY FMP_ENTRY(0x289cau, gemdos_fcreate)  /* transfer_game_file's open and transfer functions, as */
#define GEMDOS_FOPEN_ENTRY  FMP_ENTRY(0x289e6u, gemdos_fopen)   /* save_game_file and load_game_file pass them */
#define GEMDOS_FREAD_ENTRY  FMP_ENTRY(0x28a1au, gemdos_fread)
#define GEMDOS_FWRITE_ENTRY FMP_ENTRY(0x28a3cu, gemdos_fwrite)
#define EMBLEM_BANK_BYTES   0x820                /* the slots' emblem bank, saved with the game */
#define SAVE_BUFFER_BYTES   0x1400               /* pack_game_state's output */
int32_t transfer_game_file(const char *name, uint32_t open_fn, uint32_t io_fn);         /* $1D510 */
int16_t save_or_load_dialog(int16_t saving);                                           /* $1D39A */
int16_t save_game_file(const char *name);                                              /* $1D4BA */
int16_t load_game_file(const char *name);                                              /* $1D4E0 */
uint8_t *walk_game_state(uint8_t *cursor, uint32_t mover);                             /* $1D6BC */
uint8_t *pack_game_state(void);                                                        /* $1D694 */
uint8_t *unpack_game_state(void);                                                      /* $1D6A8 */
uint8_t *pak_entry(uint8_t *container, int16_t index);                                 /* $1D7F8 */
void init_settings_record(int16_t *record, int16_t flags);                              /* $19304 */
void copy_sprite(const uint8_t *src, uint8_t *dst);                                    /* $1E07A */

extern uint8_t *emblem_choice_sprites;           /* $2BAE4: emblemes.spr's bank, the choosable emblems */
#define EMBLEM_CHOICES      6
extern const int16_t emblem_choice_x[EMBLEM_CHOICES], emblem_choice_y[EMBLEM_CHOICES];   /* $29C6A, $29C76: where each is drawn */
#define SETUP_SLOTS         4
extern const int16_t chosen_emblem_x[SETUP_SLOTS], chosen_emblem_y[SETUP_SLOTS];   /* $29C5A, $29C62: each slot's emblem */
extern int16_t player_slot_used[SETUP_SLOTS];    /* $2BAD8: the set-up slot has a player */
extern int16_t setup_icons_first;                /* $2BAE2: draw_setup_screen's first icon (draw_setup_icons' argument) */
extern int16_t setup_slot;                       /* $2BAE0: the set-up slot 0..3 being chosen for */
#define EMBLEM_FILE_BYTES   0x240                /* ...its size: a one-entry bank (EMBLEM_FILE_FIRST), the sprite, the name */
#define EMBLEM_FILE_FIRST   4                    /* ...the entry's offset, past the bank's one header long */
#define SPRITE_GROUPS_BYTE  0                    /* a sprite's first byte: its width in 16-pixel groups */
#define SPRITE_ROWS_BYTE    1                    /* ...its second: its height in rows */
#define EMBLEM_SPRITE_GROUPS 2                   /* an emblem's sprite (a file's, the editor's): 32 pixels wide... */
#define EMBLEM_ROWS_MIN     29                   /* ...and high enough for every row the editor reaches (to 28: the pinned FILL_Y_MAX) */
#define EMBLEM_ROWS_MAX     31                   /* ...as every stock and editor emblem; 32 overran a set-up slot (STATUS.md bugs A, B) */
#define SPRITE_HEADER_BYTES 2                    /* a sprite's width and height bytes, before its rows */
#define SPRITE_GROUP_BYTES  8                    /* ...each row a group's four plane words */
#define EMBLEM_BLOCK_MAX    0x258                /* the largest block an emblem file is read into (emblem.h EDITOR_BANK_BYTES) */
#ifndef FMP_PINNED
int load_emblem_bank(const char *name, uint8_t *block, uint32_t room);   /* the release's checked *.EMB load (files.c) */
#endif
#define EMBLEM_FILE_NAME    0x202                /* ...and where the file's player name lies */
#define TIME_HAND_ENTRIES   10                   /* per turn time 0..9 */
extern const int16_t time_hand_dx[TIME_HAND_ENTRIES], time_hand_dy[TIME_HAND_ENTRIES];   /* $29D2C, $29D40: the clock hand's end */
#define SETUP_BUTTON_ENTRIES 17                  /* setup_buttons: the screen's 16 buttons, RECT_NONE ended */
extern const int16_t setup_buttons[SETUP_BUTTON_ENTRIES][RECT_ENTRY_WORDS];   /* $29C82 */
#define PAK_PICTURE_OFFSET  40                   /* an unpacked .PAK picture's pixels, past its header */
#define SETUP_CELL_FRAME    33                   /* draw_setup_screen: a frame from 1 before an emblem cell to 33 past it */
#define SETUP_FRAME_COLOUR  11
#define SETUP_HUMAN_X       16                   /* ...the human and computer buttons' cells */
#define SETUP_COMPUTER_X    64
#define SETUP_KIND_Y        159
#define SETUP_TEXT_INK      10
#define SETUP_TEXT_PAPER    4
#define SETUP_CLOCK_X       128                  /* ...the turn time's clock centre */
#define SETUP_CLOCK_Y       176
void draw_setup_screen(int16_t slot, int16_t computer, int16_t all_framed);            /* $1DDB8 */
#define COMPUTER_NAME_COUNT 12                   /* computer_names: one per emblemes.spr emblem */
extern const char *const computer_names[COMPUTER_NAME_COUNT];   /* $2963C: each computer opponent's name, in TEXT */
void draw_setup_icons(int16_t first);                                                  /* $1DF78 */
void draw_chosen_emblems(void);                                                        /* $1DFCE */
void pick_computer_opponent(int16_t kind, int16_t slot);                               /* $1E024 */
#define SLOT_EMBLEM_BYTES   0x202                /* ...an emblem moved (its sprite and two more bytes) */
#define SLOT_EMBLEM_SWAP_BYTES 0x200             /* ...and swapped */
#define SLOT_SHUFFLES       100                  /* the random swaps after the compaction */
void compact_player_slots(void);                                                       /* $1E0F0 */
void player_setup_screen(void);                                                        /* $1D81E */
#define WAIT_2S_FRAMES      100                  /* wait_2s: Vsyncs (50 Hz) */
#define CLICK_WAIT_FRAMES   200                  /* wait_click_or_4s: Vsyncs at most */
void wait_2s(void);                                                                     /* $11B7E */
void wait_click_or_4s(void);                                                            /* $10450 */
#define GAME_DISK_FILE      "toutspr.pak"        /* the original's at $1D268, in TEXT: on the game disk only */
int32_t game_disk_present(void);                                                        /* $1D238 */
#ifndef FMP_PINNED
#define FIRST_HARD_DRIVE    2                    /* Dgetdrv: 0 A:, 1 B:, then the hard disk's partitions from C: */
void show_banner(const char *text);              /* the release's: a message over the shown screen, till swap_screens (dialogs.c) */
int on_hard_disk(void);                          /* the release's: the game runs from C: or up, no disk to swap (dialogs.c) */
int choose_saved_game(void);                     /* the release's load dialog, from the menu: 1 a game read, 0 cancelled (disk.c) */
void restore_saved_game(void);                   /* ...and that game put in place, once the game's buffers exist */
#endif
uint8_t *load_file(const char *name, uint8_t *buffer);                                 /* $19414 */
#define SAVE_NAMES_BYTES    3000                 /* list_save_files: the name slots' area, cleared first */
#define SAVE_NAME_SLOT      13                   /* ...a name per 13 bytes (8.3 and its NUL) */
#define DTA_NAME            0x1e                 /* the found file's name in a GEMDOS DTA */
#define SAVE_NAMES_MAX      (SAVE_NAMES_BYTES / SAVE_NAME_SLOT - 1)   /* the release's most: draw_file_list_page reads one slot more */
int16_t list_save_files(int16_t attr, const char *pattern, char *names);                /* $1E44A */
#define FSEEK_FROM_END      2
/* ---- draw_overview_legend: the overview's right-hand side ---- */
#define SMALL_FONT_GLYPHS   11                   /* small_font: the legend's and the minimap's glyphs, 8 rows each */
#define SMALL_FONT_BYTES    (SMALL_FONT_GLYPHS * 8)
extern uint8_t small_font[SMALL_FONT_BYTES];   /* $29420: swapped in for the legend and the minimap */
#define LEGEND_KIND_ENTRIES 10                   /* legend_kind_bits: per unit type 0..9 */
extern const uint16_t legend_kind_bits[LEGEND_KIND_ENTRIES];   /* $2949C: per unit type, its bit in view_kinds */
#define LEGEND_KINDS        9                    /* unit types 1..8 have a marker, except the turret */
extern const int16_t legend_kind_x[LEGEND_KINDS], legend_kind_y[LEGEND_KINDS];   /* $29ADA, $29AEC: each marker's place */
#define LEGEND_X            0xb0                 /* a column per player, 32 px apart: its emblem, then its astronefs */
#define LEGEND_COLUMN       32
#define LEGEND_EMBLEM_Y     0x40
#define LEGEND_ASTRONEF_Y   0x41                 /* an astronef's swatch, 8 px apart, 2 x 5 */
#define LEGEND_ASTRONEF_STEP 8
#define LEGEND_SWATCH_DX0   1                    /* ...from the column's x */
#define LEGEND_SWATCH_DX1   2
#define LEGEND_SWATCH_ROWS  5
#define LEGEND_PLAYER_MARK_Y 0x59                /* a selected player's mark */
#define LEGEND_KIND_DY      0x19                 /* a selected kind's mark, below its position */
#define LEGEND_MARK         2                    /* a mark's size */
#define LEGEND_MARK_COLOUR  12
#define LEGEND_INK          12
#define LEGEND_PAPER        0
#define LEGEND_ORE_X        0xf3                 /* the ore, low water and high water marks */
#define LEGEND_ORE_Y        0x79
#define LEGEND_WATER_X      0x113
#define LEGEND_WATER_Y1     0x99                 /* (minimap_high_water's mark) */
#define LEGEND_WATER_Y2     0xb9                 /* (minimap_low_water's) */
void draw_overview_legend(void);                                                        /* $1B38E */
/* ---- draw_overview_frame ---- */
#define SCREEN_MAX_X        0x13f
#define SCREEN_MAX_Y        0xc7
#define FRAME_LEFT_X1       0xa3                 /* the minimap side, ... */
#define FRAME_LEFT_COLOUR   5
#define MINIMAP_BOX_X0      0x0a                 /* ...the minimap's box in it, ... */
#define MINIMAP_BOX_Y0      0x08
#define MINIMAP_BOX_X1      0x97
#define MINIMAP_BOX_Y1      0xc1
#define MINIMAP_BOX_COLOUR  0
#define LEGEND_SIDE_X0      0xa4                 /* ...and the legend side */
#define LEGEND_SIDE_COLOUR  4
#define FRAME_CORNER        2                    /* a frame piece drawn again by its bottom at (0x133, 0xc3) */
#define FRAME_CORNER_X      0x133
#define FRAME_CORNER_Y      0xc3
#define FRAME_LEGEND_TOP    6                    /* SCORE_ASTRONEF_SPRITES' legend header */
#define FRAME_POINTS_X      0xc4                 /* the action points and the turn number, on one row */
#define FRAME_TURN_X        0xac
#define FRAME_DIGITS_Y      0x2d
#define FRAME_DECORS        16                   /* the decorations: x, y, sprite (score_astronef_sprites) */
extern const int16_t frame_decor_x[FRAME_DECORS], frame_decor_y[FRAME_DECORS], frame_decor_sprite[FRAME_DECORS];   /* $29AFE.. */
extern const int16_t frame_kind_sprite[FRAME_DECORS];   /* $29B5E: the unit sprite shown in each slot, < 0 none */
#define FRAME_PIECES        11                   /* the frame pieces: x, bottom y (frame_piece_sprites) */
extern const int16_t frame_piece_x[FRAME_PIECES], frame_piece_y[FRAME_PIECES];   /* $29B7E, $29B94 */
#define FRAME_ORE_SLOT      12                   /* that slot shows the ore icon (icon_sprites' 1), 3 px in */
#define FRAME_ORE_DXY       3
#define FRAME_NAME_FORMAT   "%s"                 /* the original's at $1C0D0, in TEXT */
#define FRAME_NAME_X        0xae                 /* the name centred in 0x88 px from here, at y 0x20 */
#define FRAME_NAME_WIDTH    0x88
#define FRAME_NAME_Y        0x20
#define FRAME_INK           10
#define FRAME_PAPER         4
void draw_overview_frame(void);                                                         /* $1BE38 */
/* ---- draw_minimap: the whole board, 5 px a hex, in the overview's box ---- */
#define MINIMAP_CLIP_X0     0x0c                 /* the box, set as the horizontal clip for the call */
#define MINIMAP_CLIP_X1     0xa4
#define MINIMAP_TOP         8                    /* a column of hexes per 5 px down from here, a hex per 6 px across */
#define MINIMAP_COLUMN_STEP 5
#define MINIMAP_HEX_STEP    6
#define MINIMAP_ODD_X       7                    /* an odd column: its 24 hexes from x 7; an even one 23 from x 10 */
#define MINIMAP_EVEN_X      10
#define MINIMAP_ZONE_BITS   0xf
extern const int16_t minimap_zone_colours[MINIMAP_ZONE_BITS + 1];   /* $29756: per landing-zone value, its colour */
extern const int16_t minimap_class_shades[TIDES * TERRAIN_CLASS_COUNT];   /* $290D0: per tide, a terrain class's shade ... */
#define MINIMAP_SHADES      5
extern const int16_t minimap_shade_colours[MINIMAP_SHADES];   /* $28F22: ...and per shade, its colour */
#define MINIMAP_PLAYER_SHIFT 4                   /* view_players' bits, moved to hex_flags' occupation bits */
#define MINIMAP_PLAYER_BITS 0xf0
#define MINIMAP_MARK_INK    1
#define MINIMAP_MARK        '*'
#define MINIMAP_ORE_KIND    0x200                /* the second pass's kind bit, player bits and character for ore */
#define MINIMAP_ORE_COLOUR  1
#define MINIMAP_ORE_CHAR    9
#define MINIMAP_OWNERS      6                    /* minimap_owner_bits: per unit owner 0..5 */
extern const uint16_t minimap_owner_bits[MINIMAP_OWNERS];   /* $29490: per owner, its bit in view_players */
extern const int16_t minimap_slot_colours[MAX_PLAYERS + 1];   /* $29484: per slot, its colour */
extern const int16_t minimap_pontoon_colour;     /* $2948E: a pontoon's colour (its kind bit: legend_kind_bits[PONTOON]) */
#define MINIMAP_PONTOON_CHAR (PONTOON - 1)
#define MINIMAP_WRECK_CHAR  10                   /* a destroyed turret */
#define MINIMAP_ALL_PLAYERS 0xffff
#define MINIMAP_CHAR_BASE   0x20                 /* the small font's glyph n is character n + 0x20 */
void draw_minimap(void);                                                                /* $1B5D0 */
void draw_overview(int16_t redraw);                                                     /* $1B590 */
#define OVERVIEW_ALL_KINDS  0xffff               /* overview_screen: minimap_kinds with view_all_kinds set ... */
#define OVERVIEW_FIXED_KINDS 0x300               /* ... else view_kinds' kinds and these two, always shown */
#define OV_KIND_BASE        5                    /* a choice's legend_kind_bits entry: choice - 5 */
#define PREVIEW_VBLS        3                    /* ...each preview frame lasts three VBLs */
#define OVERVIEW_TIDE_KEY   SCANCODE_ENTER       /* keypad Enter cycles the minimap's tide */
#define TIDE_KEY_UP_WAIT_PC 0x1bab4u             /* ...and its release, waited for at the original's re-read of LAST_KEY */
#define SELECT_RIGHT        1                    /* poll_select_input: mouse_buttons when one is down (the IKBD's header bits */
#define SELECT_LEFT         2                    /* %LR: 1 the right button, 2 the left), else Tab 1, Return / Enter 2 */
#define OVERVIEW_LEGEND_ENTRIES 17               /* the legend's and the minimap's hit rects (their ids are the choices), ended */
extern const int16_t overview_legend_rects[OVERVIEW_LEGEND_ENTRIES][RECT_ENTRY_WORDS];   /* $294B0 */
#define OVERVIEW_FRAME_W    60                   /* the board view's frame on the minimap */
#define OVERVIEW_FRAME_H    45
#define OVERVIEW_FRAME_COLOUR 1
#define OVERVIEW_TIMER_X    292
#define OVERVIEW_TIMER_Y    45
#define OVERVIEW_TIMER_INK  1
#define OVERVIEW_TIMER_PAPER 13
#define OVERVIEW_CURSOR_SHAPE 1                  /* the overview's cursor: CURSOR_SHAPES' first */
void overview_screen(void);                                                             /* $1B952 */
uint32_t return_zero(void);                                                             /* $11192 */

/* a supervisor routine's `move #$2700,sr`: interrupts masked (IPL 7); Supexec, which runs such routines, restores the
 * caller's SR */
static inline void mask_interrupts(void)
{
    __asm__ volatile("move.w #0x2700,%%sr" ::: "cc", "memory");
}

#endif
