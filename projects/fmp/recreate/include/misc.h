/* Small helpers from the overview, disk, platform and setup modules (src/overview.c, disk.c, platform.c,
 * setup.c, game.c). */
#ifndef FMP_MISC_H
#define FMP_MISC_H

#include <stdint.h>

#include "fmp.h"

#define TIDE                FMP_ADDR(0x2ab5au)   /* 0 normal, 1 low, 2 high */
#define TIDE_NORMAL         0
#define TIDE_LOW            1                    /* (most readers take any other value as high) */
#define TIDE_HIGH           2                    /* (play_turn switches on exactly 0, 1, 2) */
#define MINIMAP_TIDE        FMP_ADDR(0x2b1d0u)   /* the tide the minimap colours were set for */
#define MINIMAP_LOW_WATER   FMP_ADDR(0x2b1d4u)
#define MINIMAP_HIGH_WATER  FMP_ADDR(0x2b1d6u)
#define SETTINGS_DEFAULTS   FMP_ADDR(0x162bcu)   /* 32 entries of 4 bytes; the first word is the default */
#define SETTINGS_ENTRIES    32
#define SETTINGS_ENTRY_BYTES 4
#define SETTINGS_FIELDS_PER_ENTRY 4             /* one word per flag bit 0..3 */
#define SPRITE_EXTRA_WORDS  2                    /* copy_sprite copies width x height x 4 words and 2 more */

#define MOUSE_BUTTONS       FMP_ADDR(0x2a19cu)   /* byte */
#define LAST_KEY            FMP_ADDR(0x2a198u)   /* byte: the last scancode */
#define SCANCODE_RETURN     0x1c
#define SCANCODE_ENTER      0x72
#define SCANCODE_TAB        0x0f
#define BOARD_SCROLL_X      FMP_ADDR(0x2ab52u)
#define BOARD_SCROLL_Y      FMP_ADDR(0x2ab50u)
#define SCROLL_ROWS         FMP_ADDR(0x2aee8u)   /* word: -1 / 0 / +1, the view scroll edge_scroll asks for */
#define SCROLL_COLS         FMP_ADDR(0x2aee6u)
#define EDGE_SCROLL_DELAY   FMP_ADDR(0x29060u)   /* word: polls the mouse has spent at an edge */
#define EDGE_SCROLL_WAIT    4                    /* scrolling starts after this many polls */
#define EDGE_RIGHT          0x13d                /* x past this (relative to the board) is the right edge */
#define EDGE_BOTTOM         0xc5
#define EDGE_NEAR           2                    /* x or y below this is the left / top edge */

uint32_t poll_select_input(uint8_t *image);                                            /* $194E6 */
void wait_select_released(uint8_t *image);                                             /* $1951E */
void wait_for_press(uint8_t *image);                                                   /* $1952E */
#define TIMER_C_VECTOR      0x114u               /* the MFP Timer C interrupt's vector (absolute) */
#define TIMER_C_HANDLER     FMP_ADDR(0x1955cu)   /* the game's Timer C routine (asm) */
#define SAVED_TIMER_C_VECTOR FMP_ADDR(0x2b1a2u)  /* long: the vector it replaced */
void install_timer_c_sv(uint8_t *image);                                               /* $19600 */
void remove_timer_c_sv(uint8_t *image);                                                /* $19616 */
#define INSTALL_TIMER_C_SV  FMP_ADDR(0x19600u)   /* the two routines' entries, for Supexec */
#define REMOVE_TIMER_C_SV   FMP_ADDR(0x19616u)
void install_timer_c(uint8_t *image);                                                  /* $194BE */
void remove_timer_c(uint8_t *image);                                                   /* $194D2 */
#define TIMER_C_ETV_SHIM    FMP_ADDR(0x2649eu)   /* timer_c_etv_shim: calls etv_timer as TOS's own Timer C does (asm) */
#define SAVED_TIMER_C_ETV   FMP_ADDR(0x2a156u)   /* long: the vector it replaced */
#define CURSOR_OFF_SEQUENCE FMP_ADDR(0x2905cu)   /* "\033f": VT52 cursor off */
#define FDC_DELAY_COUNT     34                   /* fdc_delay's dbf count: 35 passes */
void fdc_delay(uint8_t *image, uint32_t *out);                                         /* $26482 (glue) */
void fdc_wait_done(uint8_t *image, uint32_t *out);                                     /* $26466 (glue) */
/* the DMA chip (the kit's DMA/FDC hardware group): its data word reaches the FDC register the mode word selects */
#define FDC_DATA            0xff8604u            /* the data word (a0 in the glue) ... */
#define DMA_MODE_OFFSET     2                    /* ... and the mode word beside it, (2,a0) = $ff8606 */
#define DMA_SELECT_FDC_COMMAND 0x80              /* write: the command register, read: the status */
#define DMA_SELECT_FDC_TRACK 0x82
#define DMA_SELECT_FDC_SECTOR 0x84
#define DMA_SELECT_FDC_DATA 0x86
#define DMA_SELECT_COUNT    0x90                 /* the DMA's sector count ... */
#define DMA_WRITE_DIRECTION 0x100                /* ... toggled through write and back: the DMA's status and FIFO reset */
#define DMA_ADDR_HIGH       0xff8609u            /* the DMA address counter, high to low */
#define DMA_ADDR_MID        0xff860bu
#define DMA_ADDR_LOW        0xff860du
#define FDC_STATUS_CRC_ERROR        0x08
#define FDC_STATUS_RECORD_NOT_FOUND 0x10
void dma_select(uint8_t *image, uint32_t fdc, uint16_t mode);
void fdc_read_sector_ids(uint8_t *image, uint32_t fdc, uint32_t buffer, uint16_t sector, uint32_t *out); /* $263F4 */
void fdc_force_interrupt(uint8_t *image, uint32_t fdc, uint32_t d1, uint32_t *out);     /* $2645A (glue) */
#define MFP_GPIP            0xfffa01u            /* the MFP's general-purpose inputs ... */
#define GPIP_FDC_IRQ        0x20                 /* ... bit 5: the FDC / DMA interrupt line, high while a command runs */
void hide_text_cursor(uint8_t *image);                                                 /* $192D4 */
void install_timer_c_etv_sv(uint8_t *image);                                           /* $2648C */
void timer_c_etv_shim(uint8_t *image);                                                 /* $2649E (IRQ) */
#define ETV_TIMER           0x400u               /* TOS's etv_timer: the routine the Timer C interrupt calls (absolute) */
#define TIMR_MS             0x442u               /* TOS's _timr_ms: the Timer C period in ms, its argument (absolute) */
#define MFP_ISRB            0xfffa11u            /* the MFP's in-service register B ... */
#define ISRB_TIMER_C        5                    /* ... Timer C's bit, cleared to end the interrupt */
#define ETV_STAND_IN        FMP_ADDR(0x26c3cu)   /* set_mouse_hidden: a routine with C, taking a word, for etv_timer */
void remove_timer_c_etv_sv(uint8_t *image);                                            /* $264BA */
int select_poll(uint8_t *image, uint16_t *pressed);   /* poll_select_input as a scheduled-write wait's iteration */
#define CONTERM             0x484u               /* TOS system variable (absolute, outside the program) */
#define CONTERM_KEYCLICK    0x01
#define INPUT_BUTTONS_WAIT_PC 0x1954au           /* wait_input_released's two reads (scheduled-write wait sites) */
#define INPUT_KEY_WAIT_PC   0x19550u
void wait_input_released(uint8_t *image);                                              /* $19546 */
int select_released_polled(uint8_t *image);   /* wait_select_released as scheduled-write polls */
int input_released_polled(uint8_t *image);   /* ...as scheduled-write polls of its two reads */
void disable_keyclick_sv(uint8_t *image);                                              /* $192EC */
#define DISABLE_KEYCLICK_SV FMP_ADDR(0x192ecu)   /* its entry, as main hands it to Supexec */
int16_t edge_scroll(uint8_t *image, int16_t x, int16_t y);                             /* $1937E */
void tide_colours(uint8_t *image);                                                     /* $1B90E */
#define COMPUTER_VIEW_SHOWN FMP_ADDR(0x2abf4u)   /* word: the overview stands in for the board while the computer plays */
#define AI_GRAPH_SLOTS_BYTES 0x29a0              /* computer_view_update: each class's neighbour slots, from the back screen */
void computer_view_update(uint8_t *image);                                             /* $1ECA4 */
void carve_graph_slots(uint8_t *image, uint32_t pointers, uint32_t slots);         /* in $1ECA4 and $1ECF4 */
uint32_t pack_bytes(uint8_t *image, uint32_t var, uint32_t cursor, int16_t size);      /* $1D644 */
uint32_t unpack_bytes(uint8_t *image, uint32_t var, uint32_t cursor, int16_t size);    /* $1D66C */

/* ---- the saved game: walk_game_state's variables, in its order ---- */
#define SAVE_BUFFER         FMP_ADDR(0x2ad4eu)   /* pointer: where a saved game's state is packed */
#define PACK_BYTES_ENTRY    FMP_ADDR(0x1d644u)   /* walk_game_state's two movers, as their callers pass them */
#define UNPACK_BYTES_ENTRY  FMP_ADDR(0x1d66cu)
#define SAVED_ACTION_POINTS FMP_ADDR(0x2ac08u)   /* word per player: points carried to its next turn */
#define OWNED_ASTRONEF_SLOTS FMP_ADDR(0x2ad5au)  /* 5 words per player: the player number of each astronef it holds, its own first */
#define OWNED_ASTRONEF_SLOTS_BYTES 50
#define OWNED_SLOTS_STRIDE  10
#define PLAYER_WORDS_BYTES  ((MAX_PLAYERS + 1) * 2)   /* a word per player slot 0..4 */
#define UNIT_TABLE_SAVE_BYTES 0x640              /* 100 records: the table as allocated, past its 85 */
#define AI_COMMANDS_BYTES   0x100                /* each player's command list buffer */
#define GEMDOS_FCREATE_ENTRY FMP_ADDR(0x289cau)  /* transfer_game_file's open and transfer functions, as */
#define GEMDOS_FOPEN_ENTRY  FMP_ADDR(0x289e6u)   /* save_game_file and load_game_file pass them */
#define GEMDOS_FREAD_ENTRY  FMP_ADDR(0x28a1au)
#define GEMDOS_FWRITE_ENTRY FMP_ADDR(0x28a3cu)
#define EMBLEM_BANK_BYTES   0x820                /* the slots' emblem bank, saved with the game */
#define SAVE_BUFFER_BYTES   0x1400               /* pack_game_state's output */
#define DIR_SPRITES         FMP_ADDR(0x2ad4au)   /* long: dir.spr's bank (game_main loads it); sprite 0 is the window */
#define TURN_NUMBER         FMP_ADDR(0x2abd8u)   /* word */
#define PLAYER_NAME_BYTES   (1 << PLAYER_NAME_SHIFT)
int32_t transfer_game_file(uint8_t *image, uint32_t name, uint32_t open_fn, uint32_t io_fn);  /* $1D510 */
int16_t save_or_load_dialog(uint8_t *image, int16_t saving);                           /* $1D39A */
int16_t save_game_file(uint8_t *image, uint32_t name);                                 /* $1D4BA */
int16_t load_game_file(uint8_t *image, uint32_t name);                                 /* $1D4E0 */
uint32_t walk_game_state(uint8_t *image, uint32_t cursor, uint32_t mover);              /* $1D6BC */
uint32_t pack_game_state(uint8_t *image);                                               /* $1D694 */
uint32_t unpack_game_state(uint8_t *image);                                             /* $1D6A8 */
uint32_t pak_entry(uint8_t *image, uint32_t container, int16_t index);                 /* $1D7F8 */
void init_settings_record(uint8_t *image, uint32_t record, int16_t flags);             /* $19304 */
void copy_sprite(uint8_t *image, uint32_t src, uint32_t dst);                          /* $1E07A */

#define EMBLEM_CHOICE_SPRITES FMP_ADDR(0x2bae4u)   /* pointer to emblemes.spr's bank: the choosable emblems */
#define EMBLEM_SPRITES      FMP_ADDR(0x2ad56u)   /* pointer to the player slots' emblem bank */
#define EMBLEM_CHOICES      6
#define EMBLEM_CHOICE_X     FMP_ADDR(0x29c6au)   /* word per choice: where it is drawn */
#define EMBLEM_CHOICE_Y     FMP_ADDR(0x29c76u)
#define SETUP_SLOTS         4
#define CHOSEN_EMBLEM_X     FMP_ADDR(0x29c5au)   /* word per slot */
#define CHOSEN_EMBLEM_Y     FMP_ADDR(0x29c62u)
#define SETUP_ICONS_FIRST   FMP_ADDR(0x2bae2u)   /* word: draw_setup_screen's first icon (draw_setup_icons' argument) */
#define SETUP_SLOT          FMP_ADDR(0x2bae0u)   /* word: the set-up slot 0..3 being chosen for */
#define EMBLEM_FILE_BUFFER  FMP_ADDR(0x2bae8u)   /* long: -> player_setup_screen's block for an emblem file */
#define EMBLEM_FILE_BYTES   0x240                /* ...its size: a one-entry bank (EMBLEM_FILE_FIRST), the sprite, the name */
#define EMBLEM_FILE_FIRST   4                    /* ...the entry's offset, past the bank's one header long */
#define EMBLEM_FILE_NAME    0x202                /* ...and where the file's player name lies */
#define TIME_HAND_DX        FMP_ADDR(0x29d2cu)   /* word per turn time: the set-up clock hand's end, from its centre */
#define TIME_HAND_DY        FMP_ADDR(0x29d40u)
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
void draw_setup_screen(uint8_t *image, int16_t slot, int16_t computer, int16_t all_framed);   /* $1DDB8 */
#define COMPUTER_NAMES      FMP_ADDR(0x2963cu)   /* pointer per computer opponent: its name */
#define PLAYER_NAMES        FMP_ADDR(0x29104u)   /* 32 bytes per player, from player 1 at +32 */
#define PLAYER_NAME_SHIFT   5
void draw_setup_icons(uint8_t *image, int16_t first);                                  /* $1DF78 */
void draw_chosen_emblems(uint8_t *image);                                              /* $1DFCE */
void pick_computer_opponent(uint8_t *image, int16_t kind, int16_t slot);               /* $1E024 */
#define SLOT_EMBLEM_BYTES   0x202                /* ...an emblem moved (its sprite and two more bytes) */
#define SLOT_EMBLEM_SWAP_BYTES 0x200             /* ...and swapped */
#define SLOT_SHUFFLES       100                  /* the random swaps after the compaction */
void compact_player_slots(uint8_t *image);                                             /* $1E0F0 */
void player_setup_screen(uint8_t *image);                                               /* $1D81E */
#define WAIT_2S_FRAMES      100                  /* wait_2s: Vsyncs (50 Hz) */
#define CLICK_WAIT_FRAMES   200                  /* wait_click_or_4s: Vsyncs at most */
void wait_2s(uint8_t *image);                                                           /* $11B7E */
void wait_click_or_4s(uint8_t *image);                                                  /* $10450 */
#define GAME_DISK_FILE      FMP_ADDR(0x1d268u)   /* "toutspr.pak", in TEXT: on the game disk only */
int32_t game_disk_present(uint8_t *image);                                              /* $1D238 */
int32_t load_file(uint8_t *image, uint32_t name, uint32_t buffer);                      /* $19414 */
#define SAVE_NAMES_BYTES    3000                 /* list_save_files: the name slots' area, cleared first */
#define SAVE_NAME_SLOT      13                   /* ...a name per 13 bytes (8.3 and its NUL) */
#define DTA_NAME            0x1e                 /* the found file's name in a GEMDOS DTA */
int16_t list_save_files(uint8_t *image, int16_t attr, uint32_t pattern, uint32_t names); /* $1E44A */
#define FSEEK_FROM_END      2
/* ---- draw_overview_legend: the overview's right-hand side ---- */
#define SMALL_FONT          FMP_ADDR(0x29420u)   /* the legend's font (swapped in for the call, then back) */
#define LEGEND_KIND_BITS    FMP_ADDR(0x2949cu)   /* word per unit type: its bit in VIEW_STATE_B */
#define LEGEND_KIND_X       FMP_ADDR(0x29adau)   /* word per unit type: its marker's x ... */
#define LEGEND_KIND_Y       FMP_ADDR(0x29aecu)   /* ...and y */
#define LEGEND_KINDS        9                    /* unit types 1..8 have a marker, except the turret */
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
#define LEGEND_WATER_Y1     0x99                 /* (MINIMAP_HIGH_WATER's mark) */
#define LEGEND_WATER_Y2     0xb9                 /* (MINIMAP_LOW_WATER's) */
void draw_overview_legend(uint8_t *image);                                             /* $1B38E */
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
#define FRAME_DECOR_X       FMP_ADDR(0x29afeu)   /* word per decoration (16): x, y, sprite (SCORE_ASTRONEF_SPRITES) */
#define FRAME_DECOR_Y       FMP_ADDR(0x29b1eu)
#define FRAME_DECOR_SPRITE  FMP_ADDR(0x29b3eu)
#define FRAME_DECORS        16
#define FRAME_KIND_SPRITE   FMP_ADDR(0x29b5eu)   /* word per decoration slot: the unit sprite shown there, < 0 none */
#define FRAME_PIECE_X       FMP_ADDR(0x29b7eu)   /* word per frame piece (11): x, bottom y (FRAME_PIECE_SPRITES) */
#define FRAME_PIECE_Y       FMP_ADDR(0x29b94u)
#define FRAME_PIECES        11
#define FRAME_PIECE_SPRITES FMP_ADDR(0x2b1bcu)
#define FRAME_ORE_SLOT      12                   /* that slot shows the ore icon (SPRITE_BANK_2B110's 1), 3 px in */
#define FRAME_ORE_DXY       3
#define FRAME_NAME_FORMAT   FMP_ADDR(0x1c0d0u)   /* "%s", in TEXT */
#define FRAME_NAME_X        0xae                 /* the name centred in 0x88 px from here, at y 0x20 */
#define FRAME_NAME_WIDTH    0x88
#define FRAME_NAME_Y        0x20
#define FRAME_INK           10
#define FRAME_PAPER         4
void draw_overview_frame(uint8_t *image);                                              /* $1BE38 */
/* ---- draw_minimap: the whole board, 5 px a hex, in the overview's box ---- */
#define MINIMAP_CLIP_X0     0x0c                 /* the box, set as the horizontal clip for the call */
#define MINIMAP_CLIP_X1     0xa4
#define MINIMAP_TOP         8                    /* a column of hexes per 5 px down from here, a hex per 6 px across */
#define MINIMAP_COLUMN_STEP 5
#define MINIMAP_HEX_STEP    6
#define MINIMAP_ODD_X       7                    /* an odd column: its 24 hexes from x 7; an even one 23 from x 10 */
#define MINIMAP_EVEN_X      10
#define MINIMAP_ZONE_COLOURS FMP_ADDR(0x29756u)  /* word per landing-zone value (low 4 bits): its colour */
#define MINIMAP_CLASS_SHADES FMP_ADDR(0x290d0u)  /* 5 words per tide: a terrain class's shade ... */
#define MINIMAP_SHADES_PER_TIDE 10               /* ...bytes */
#define MINIMAP_SHADE_COLOURS FMP_ADDR(0x28f22u) /* ...and word per shade: its colour */
#define MINIMAP_SHOW_ZONES  VIEW_STATE_E         /* word: landing zones instead of terrain */
#define MINIMAP_ZONE_BITS   0xf
#define MINIMAP_PLAYER_SHIFT 4                   /* VIEW_STATE_F's player bits, moved to hex_flags' occupation bits */
#define MINIMAP_PLAYER_BITS 0xf0
#define MINIMAP_MARK_INK    1
#define MINIMAP_MARK        '*'
#define MINIMAP_ORE_KIND    0x200                /* the second pass's kind bit, player bits and character for ore */
#define MINIMAP_ORE_COLOUR  1
#define MINIMAP_ORE_CHAR    9
#define MINIMAP_PLAYER_BITS_OF FMP_ADDR(0x29490u) /* word per owner: its bit for VIEW_STATE_F */
#define MINIMAP_SLOT_COLOURS FMP_ADDR(0x29484u)  /* word per slot: its colour */
#define MINIMAP_PONTOON_KIND (LEGEND_KIND_BITS + 2 * PONTOON)  /* a pontoon's kind bit, read as such ... */
#define MINIMAP_PONTOON_COLOUR FMP_ADDR(0x2948eu) /* ...and colour */
#define MINIMAP_PONTOON_CHAR (PONTOON - 1)
#define MINIMAP_WRECK_CHAR  10                   /* a destroyed turret */
#define MINIMAP_ALL_PLAYERS 0xffff
#define MINIMAP_CHAR_BASE   0x20                 /* the small font's glyph n is character n + 0x20 */
void draw_minimap(uint8_t *image);                                                     /* $1B5D0 */
void draw_overview(uint8_t *image, int16_t redraw);                                    /* $1B590 */
#define OVERVIEW_ALL_KINDS  0xffff               /* overview_screen: VIEW_STATE_C with VIEW_STATE_A set ... */
#define OVERVIEW_FIXED_KINDS 0x300               /* ... else VIEW_STATE_B's kinds and these two, always shown */
#define OV_KIND_BASE        5                    /* a choice's LEGEND_KIND_BITS entry: choice - 5 */
#define PREVIEW_VBLS        3                    /* ...each preview frame lasts three VBLs */
#define OVERVIEW_TIDE_KEY   SCANCODE_ENTER       /* keypad Enter cycles the minimap's tide */
#define TIDE_KEY_UP_WAIT_PC 0x1bab4u             /* ...and its release, waited for at the original's re-read of LAST_KEY */
#define SELECT_LEFT         1                    /* poll_select_input: the left button (or Tab), the right (or Return) */
#define SELECT_RIGHT        2
#define OVERVIEW_LEGEND_RECTS FMP_ADDR(0x294b0u) /* the overview's legend and minimap hit rects: their ids are the choices */
#define OVERVIEW_FRAME_W    60                   /* the board view's frame on the minimap */
#define OVERVIEW_FRAME_H    45
#define OVERVIEW_FRAME_COLOUR 1
#define OVERVIEW_TIMER_X    292
#define OVERVIEW_TIMER_Y    45
#define OVERVIEW_TIMER_INK  1
#define OVERVIEW_TIMER_PAPER 13
#define OVERVIEW_CURSOR_SHAPE 1                  /* the overview's cursor: CURSOR_SHAPES' first */
void overview_screen(uint8_t *image);                                                  /* $1B952 */
uint32_t return_zero(uint8_t *image);                                                  /* $11192 */

/* a supervisor routine's `move #$2700,sr`: interrupts masked (IPL 7) on target, nothing a host case can see; Supexec,
 * which runs such routines, restores the caller's SR */
static inline void mask_interrupts(void)
{
#ifdef FMP_TARGET
    __asm__ volatile("move.w #0x2700,%%sr" ::: "cc", "memory");
#endif
}

#endif
