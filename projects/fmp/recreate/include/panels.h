/* The panels' sprite drawers (src/panels.c): digits, the turn timer, the message bar. */
#ifndef FMP_PANELS_H
#define FMP_PANELS_H

#include <stdint.h>

#include "fmp.h"

#define DIGIT_SPRITES       FMP_ADDR(0x2b122u)   /* pointer to the digit sprite bank, 0..9 */
#define CADRE_SPRITES       FMP_ADDR(0x2b126u)   /* pointer to cadre.pak's bank: the message bar's pieces */
#define DIGIT_PIXELS        8                    /* one digit sprite across */
#define TIMER_MINUTES       FMP_ADDR(0x2ae2au)   /* word: the turn's time left, as three digits */
#define TIMER_TENS          FMP_ADDR(0x2ae2cu)
#define TIMER_SECONDS       FMP_ADDR(0x2ae26u)
#define PENDING_MOVE_COST   FMP_ADDR(0x2ae62u)   /* word: the action points the selected move would cost */
#define BONUS_ACTION_POINTS FMP_ADDR(0x2abfcu)   /* word: added to the points shown */
#define ACTION_POINTS_SPENT FMP_ADDR(0x2abfau)
#define BAR_LEFT            0                    /* cadre.pak sprites: the bar's left end, right end, middle */
#define BAR_RIGHT           1
#define BAR_MIDDLE          2
#define BAR_CHAR_PIXELS     8                    /* the bar's pieces are one character across */
#define BAR_ENDS            3                    /* draw_message_bar: the width less the two ends and one more */

/* ---- the unit info panels: a frame, then what the unit carries or can still fire ---- */
#define PANEL_FRAME_SPRITES FMP_ADDR(0x2b118u)   /* pointer to the bank holding the panel frame */
#define SHOT_SPRITES        FMP_ADDR(0x2b114u)   /* pointer to the bank holding the shot icon */
#define ORE_SPRITES         FMP_ADDR(0x2b108u)   /* pointer to the ore items' bank (item - ORE_FIRST) */
#define UNIT_SPRITES        FMP_ADDR(0x2b10cu)   /* pointer to the units' bank */
#define UNIT_SPRITE_DY      FMP_ADDR(0x296d6u)   /* word per unit sprite: its vertical offset in a panel */
#define PLAYER_COLOURS      FMP_ADDR(0x29478u)   /* word per player: the palette index of its colour */
#define PANEL_FRAME         5                    /* sprites: the frame (PANEL_FRAME_SPRITES), a shot (SHOT_SPRITES) */
#define PANEL_SHOT          6
#define SWATCH_X0           30                   /* the owner's colour swatch, from the frame's corner */
#define SWATCH_Y0           18
#define SWATCH_X1           36
#define SWATCH_Y1           22
#define SHOTS_DX            16                   /* the shot icons' row, from the frame's corner, 64 px apart */
#define SHOTS_DY            46
#define SHOT_STEP           64
#define CARGO_DY            32                   /* the cargo row, from the frame's corner, 32 px a slot */
#define CARGO_STEP          32
#define CRAB_SLOTS          2
#define BARGE_SLOTS         4
#define PONTOON_SPRITE      0x38                 /* a unit's sprite: a pontoon's, else (type - 1) * 8 + 6 */
#define UNIT_SPRITE_STRIDE  8
#define UNIT_SPRITE_BASE    6
#define TANK_SPRITE         6                    /* the layer panel's reserve icons */
#define CRAB_SPRITE         0x26
void draw_panel_frame(uint8_t *image, int16_t x, int16_t y, uint32_t unit);            /* $15474 */
void draw_combat_unit_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit);      /* $154E4 */
void draw_crab_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit);             /* $15542 */
void draw_layer_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit);            /* $15626 */
void draw_barge_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit);            /* $15706 */
#define ZONE_MARK_COLOUR    1                    /* draw_zone_overlay: a 4x4 mark at the hex's centre */
#define ZONE_MARK_OFFSET    16
#define ZONE_MARK_END       19
#define OVERLAY_COLUMNS     9                    /* the board view's columns */
#define OVERLAY_ROWS_ODD    11                   /* ...and hexes across: an odd column has one more, half off */
#define OVERLAY_ROWS_EVEN   10
#define OVERLAY_ODD_X       (-16)
#define OVERLAY_TOP         (-8)
#define HEX_PIXELS_DOWN     24                   /* a column's hexes from the next column's */
#define HEX_PIXELS_ALONG    32
#define ACTION_MODE         FMP_ADDR(0x2ae36u)   /* word: the turn loop's mode (1 information) */
#define MODE_INFORMATION    1
#define MODE_MOVE           2                    /* ACTION_MODE: moving units (end_unit_action) */
#define ASTRONEF_BAR_X0     0x50                 /* draw_astronef_panel: the status bar, from the frame's corner */
#define ASTRONEF_BAR_Y0     0x0d
#define ASTRONEF_BAR_X1     0x7d
#define ASTRONEF_BAR_Y1     0x19
#define ASTRONEF_STUCK_COLOUR 12
#define ASTRONEF_FREE_COLOUR 7
#define ASTRONEF_TALLY_X    0x64                 /* the tally (two digit sprites), or the icon instead of it */
#define ASTRONEF_ICON_X     0x58
#define ASTRONEF_TALLY_Y    16
#define ASTRONEF_HOLD_SLOTS 4
#define ASTRONEF_TALLY_INK  1
#define ASTRONEF_TALLY_PAPER 2
void draw_zone_overlay(uint8_t *image, int16_t col, int16_t row);                      /* $15EB2 */
#define HEX_HALF_WIDTH      16                   /* draw_hex_outline: a 32x32 hex, its top vertex at (x, y) */
#define HEX_SHOULDER        8                    /* the side edges' rows, y + 8 .. y + 24 */
#define HEX_HEIGHT          32
void draw_hex_outline(uint8_t *image, int16_t x, int16_t y, int16_t colour);            /* $15F6A */
void draw_astronef_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit, int16_t first);   /* $15804 */
/* ---- draw_status_panel ---- */
#define STATUS_FRAME        0                    /* PANEL_FRAME_SPRITES: the panel, then a line sprite per line */
#define PANEL_BUTTONS_ENABLED FMP_ADDR(0x2abf8u) /* word: the button rows that respond, one sprite each */
#define STATUS_LINE_Y       0x2b                 /* ...from here, 24 px apart */
#define STATUS_LINE_STEP    24
#define STATUS_EMBLEM_DX    8                    /* the player's emblem */
#define STATUS_EMBLEM_DY    6
#define STATUS_BAR_X        0x2d                 /* the owned astronefs' bar: their colours side by side */
#define STATUS_BAR_Y0       0x1c
#define STATUS_BAR_Y1       0x22
#define STATUS_BAR_WIDTH    21
#define STATUS_TIMER_DX     0x2c                 /* the timer, or three blank digits */
#define STATUS_TIMER_DY     9
#define STATUS_POINTS_DX    0x30                 /* the action points */
#define STATUS_POINTS_DY    0x13
#define STATUS_TURN_X       0x128                /* the turn number and the player's name, at the bottom */
#define STATUS_NAME_X       8
#define STATUS_BOTTOM_Y     0xbe
#define STATUS_NAME_FORMAT  FMP_ADDR(0x15c16u)   /* "%s", in TEXT */
#define STATUS_TEXT_INK     1
#define STATUS_TEXT_PAPER   13
void draw_status_panel(uint8_t *image, int16_t x, int16_t y, int16_t show_timer);      /* $159FC */
void draw_selected_unit_panel(uint8_t *image, int16_t x, int16_t y, int16_t unit_no, int16_t first);   /* $1A19C */
/* draw_unit_icon: sprite numbers in UNIT_SPRITES are base + facing, a type's eight facings from (type - 1) * 8 */
#define ICON_FACINGS_PER_TYPE 8
#define ICON_TURRET_TOP     0x18                 /* the turret's gun, over its base */
#define ICON_CRAB           0x20
#define ICON_BARGE_EMPTY    0x28                 /* a loaded barge comes from SPRITE_BANK_2B110 instead */
#define ICON_LAYER          0x30
#define ICON_PONTOON        0x38                 /* one sprite, whatever the facing */
#define ICON_CARGO_DY       4                    /* a crab's cargo sits 4 px lower than a unit would */
#define ICON_CARGO_SPREAD   16                   /* two cargo units: 8 px left, then 16 px right */
#define ICON_TURRET_BASE    1                    /* in SHOT_SPRITES: a turret's base, its wreck, the astronef */
#define ICON_TURRET_WRECK   2
#define ICON_ASTRONEF_ODD   4                    /* odd facings, 3 px up; even ones 3 px left */
#define ICON_ASTRONEF_EVEN  5
#define ICON_ASTRONEF_NUDGE 3
#define BARGE_ICON_DX       FMP_ADDR(0x28f8cu)   /* signed byte per facing: the barge sprite's offset */
#define BARGE_ICON_DY       FMP_ADDR(0x28f94u)
#define OWNER_DOT_FROM      15                   /* the owner's colour: a 3x3 dot at (x+15, y+15)..(x+17, y+17) */
#define OWNER_DOT_TO        17
void draw_unit_icon(uint8_t *image, int16_t unit_no, int16_t x, int16_t y, uint32_t screen);   /* $15004 */
#define VIEW_COLUMNS        9                    /* draw_board_units: the view's columns, each a screen row of hexes */
#define VIEW_ROWS_EVEN      10                   /* hexes drawn in an even column, an odd one one more, 16 px left */
#define VIEW_ODD_SHIFT      16
#define VIEW_HEX_X          32                   /* screen step per board row ... */
#define VIEW_HEX_Y          24                   /* ... and per board column */
#define VIEW_TOP_Y          (-8)                 /* the first column's y */
#define VIEW_CLIP_BOTTOM    200
#define BARGE_LAST          (BARGE_FIRST + MAX_PLAYERS - 1)
#define ASTRONEF_LAST       (ASTRONEF_FIRST + MAX_PLAYERS - 1)
void draw_board_units(uint8_t *image, int16_t first_col, int16_t first_row);           /* $1490E */
#define TERRAIN_TILES       SPRITE_BANK_2AF04    /* pointer: the terrain bank, a 32x32 tile per terrain value */
#define HEX_OVERLAY_BANK    FMP_ADDR(0x2ab56u)   /* pointer: a one-tile bank start_game builds (16x32, colour 10) */
#define HEX_OVERLAY_ON      GAME_SETTING_B       /* word: nonzero, the overlay tile drawn over every hex */
void draw_terrain(uint8_t *image, uint32_t map, int16_t first_col, int16_t first_row, int16_t to_buffer);   /* $1480A */
#define STATUS_PANEL_SHOWN  FMP_ADDR(0x2abd6u)   /* word: the status panel is up (redraw_board redraws it) */
void redraw_board(uint8_t *image);                                                     /* $14FB8 */
#define SHOT_ANIMATING      FMP_ADDR(0x2b1aau)   /* word: 1 while animate_shot runs */
#define SHOT_TARGET_FRAMES  5                    /* animate_shot: the target (record 0) drawn under these first frames,
                                                    then record 0 cleared */
void animate_shot(uint8_t *image, int16_t x, int16_t y);                                /* $20C74 */
#define PATH_STEP_END       32000                /* animate_path: the step list's end */
#define PATH_FRAMES_PER_STEP 2                   /* ...half a step a frame */
#define TERRAIN_VIEW_WIDTH  64                   /* show_hex_terrain's window, centred on the screen */
#define TERRAIN_VIEW_HEIGHT 60
#define TERRAIN_SPRITE_DX   16                   /* ...the terrain sprite from its corner, and the hex outline */
#define TERRAIN_SPRITE_DY   8
#define TERRAIN_OUTLINE_DX  32
#define TERRAIN_CLASS_SPRITES FMP_ADDR(0x28f9cu) /* word per terrain class: its sprite in SPRITE_BANK_2AF04 */
#define LOOK_PANEL_MAX_X    256                  /* look_at_board: the status panel kept left of this */
#define LOOK_DONE_BUTTON    12                   /* ...the panel button that ends the look with 1 */
int16_t scroll_view_to(uint8_t *image, int16_t col, int16_t row, int16_t to_col, int16_t to_row);   /* $18382 */
int32_t animate_path(uint8_t *image, int16_t x, int16_t y, int16_t unit_no, int16_t orientation, uint32_t step_xs,
                     uint32_t step_ys, int16_t skippable);                            /* $18442 */
void show_hex_terrain(uint8_t *image, int16_t col, int16_t row);                       /* $15DCE */
int16_t look_at_board(uint8_t *image);                                                 /* $14EAC */
#define PANEL_X_SNAP        0xfff0               /* a dragged panel's x, snapped to 16 pixels */
#define UNIT_PANEL_RECTS_PTR FMP_ADDR(0x2aee2u)  /* pointer: the selected unit's panel rects, at the panel */
#define LIST_FORCE_SCROLL_DOWN FMP_ADDR(0x2ae66u) /* word: forces handle_unit_panel_click's button 5 (scroll down)... */
#define LIST_FORCE_SCROLL_UP FMP_ADDR(0x2ae64u)   /* ...and its button 6 (up) */
#define UNIT_LIST_SCROLL_MAX 72
enum layer_panel_button { LAYER_BUTTON_ORE, LAYER_BUTTON_TANK, LAYER_BUTTON_PONTOON, LAYER_BUTTON_CRAB, LAYER_SLOT_BUTTONS };
enum unit_panel_button { UNIT_BUTTON_SCROLL_DOWN = 5, UNIT_BUTTON_SCROLL_UP, UNIT_BUTTON_DRAG, UNIT_BUTTON_CLOSE, UNIT_BUTTON_TOGGLE };
void drag_unit_panel(uint8_t *image, int16_t unit_no, uint32_t x, uint32_t y, int16_t grab_x, int16_t grab_y, int16_t scroll);   /* $1AFA0 */
void drag_status_panel(uint8_t *image, uint32_t x, uint32_t y, int16_t grab_x, int16_t grab_y, int16_t unit_x, int16_t unit_y,
                       int16_t unit_no, int16_t scroll, int16_t overview);            /* $1B08E */
int16_t handle_unit_panel_click(uint8_t *image, int16_t selected, uint32_t panel_x, uint32_t panel_y, uint32_t scroll, int16_t x,
                                int16_t y);                                           /* $1B184 */
void render_view_to_buffer(uint8_t *image);                                            /* $1C1A0 */
/* ---- animate_unit_move ---- */
#define UNIT_TURN_TABLE     FMP_ADDR(0x29baau)   /* word [facing * 6 + towards]: the facing one turn nearer `towards` */
#define UNIT_TURN_ROW       12                   /* ...a facing's row of six words */
#define UNIT_STEP_DX        FMP_ADDR(0x29bf2u)   /* word per facing: the slide's x step a frame, in half pixels */
#define UNIT_STEP_DY        FMP_ADDR(0x29bfeu)   /* ...and its y step */
#define MOVE_SFX_SHIP       5                    /* sfx_loop entries: a barge's or a boat's move... */
#define MOVE_SFX_LAND       6                    /* ...anything else's */
#define MOVE_VIEW_MIN       (-32)                /* a path hex outside these screen bounds recentres the view */
#define MOVE_VIEW_X_MAX     320
#define MOVE_VIEW_Y_MAX     199
#define MOVE_TURN_VSYNCS    5                    /* VBLs waited after each turn's frame */
#define MOVE_SLIDE_FRAMES   15                   /* frames of the slide to the next hex */
void animate_unit_move(uint8_t *image, int16_t unit_no, int16_t steps, uint32_t cols, uint32_t rows);  /* $1C1E4 */
void draw_number_sprites(uint8_t *image, int16_t value, int16_t x, int16_t y);         /* $1A2AA */
void draw_timer(uint8_t *image, int16_t x, int16_t y);                                 /* $15C1A */
void draw_action_points(uint8_t *image, int16_t x, int16_t y);                         /* $15C86 */
void draw_message_bar(uint8_t *image, int16_t x, int16_t y, int16_t width);            /* $15D4C */

#endif
