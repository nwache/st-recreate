/* The human player's turn (src/turn.c): human_turn_loop and the turn chain above it. */
#ifndef FMP_TURN_H
#define FMP_TURN_H

#include <stdint.h>

#include "fmp.h"
#include "cursor.h"                              /* mode_cursor_shapes */
#include "panels.h"                              /* MODE_INFORMATION, MODE_MOVE */

/* ACTION_MODE beyond panels.h's MODE_INFORMATION (1) and MODE_MOVE (2, load / unload) */
#define MODE_PATH           0                    /* a unit moved along a path drawn hex by hex */
#define MODE_FIRE           3
#define MODE_CAPTURE        4
#define MODE_REBUILD        5                    /* a destroyed turret rebuilt */
#define MODE_MOUNTAIN       6                    /* a unit stepped onto a mountain or reef */
#define MODE_FREE_STUCK     7                    /* a stuck unit freed from another player's zone */
#define MODE_TAKE_OFF       8

#define CAPTURE_COST        1                    /* action points */
#define REBUILD_COST        2
#define STEP_COST           1                    /* modes 6 and 7 */
#define TAKE_OFF_BASE_COST  4                    /* less the astronef's turrets left */

/* human_turn_loop's keys (LAST_KEY scancodes); Return / Tab are misc.h's, Esc text.h's */
#define SCANCODE_1          0x02                 /* 1-6: the pointer one hex in direction 0-5 */
#define SCANCODE_BACKSPACE  0x0e
#define SCANCODE_Q          0x10
#define SCANCODE_W          0x11
#define SCANCODE_E          0x12
#define SCANCODE_S          0x1f
#define SCANCODE_D          0x20
#define SCANCODE_J          0x24
#define SCANCODE_TIDE       0x27                 /* the key right of L: M on the French keyboard (ikbd.c's scancode_remap_table for the others) */
#define SCANCODE_LSHIFT     0x2a
#define SCANCODE_RSHIFT     0x36
#define SCANCODE_SPACE      0x39
#define SCANCODE_F3         0x3d
#define SCANCODE_F4         0x3e
#define SCANCODE_F5         0x3f
#define SCANCODE_F7         0x41
#define SCANCODE_F8         0x42
#define SCANCODE_F9         0x43
#define SCANCODE_KEYPAD_PLUS 0x4e
#define SCANCODE_KEYPAD_7   0x67
#define SCANCODE_KEYPAD_8   0x68
#define SCANCODE_KEYPAD_9   0x69
#define SCANCODE_KEYPAD_5   0x6b
#define SCANCODE_KEYPAD_3   0x6f
#define SCANCODE_KEYPAD_MINUS 0x4a
#define SCANCODE_KEYPAD_6   0x6c
#define SCANCODE_KEYPAD_2   0x6e
#define SCANCODE_KEYPAD_0   0x70
#define SCANCODE_KEYPAD_DOT 0x71
#define SCANCODE_CONTROL    0x1d

/* PANEL_BUTTONS' ids: 0, 1 and 12 always respond; the rest a row at a time (PANEL_BUTTONS_ENABLED rows) */
#define PANEL_BUTTON_DRAG   0                    /* the panel dragged */
#define PANEL_BUTTON_ROWS   1                    /* one more row of buttons */
#define PANEL_BUTTON_PATH   2                    /* row 1 */
#define PANEL_BUTTON_LOAD   3
#define PANEL_BUTTON_FIRE   4
#define PANEL_BUTTON_CAPTURE 5                   /* row 2 */
#define PANEL_BUTTON_INFORMATION 6
#define PANEL_BUTTON_OVERVIEW 7
#define PANEL_BUTTON_REBUILD 8                   /* row 3 */
#define PANEL_BUTTON_GRID   9                    /* GAME_SETTING_B's low byte toggled */
#define PANEL_BUTTON_FREE_STUCK 10
#define PANEL_BUTTON_TAKE_OFF 11                 /* row 4, the last turn's */
#define PANEL_BUTTON_LOOK   12
#define PANEL_ROWS_MASK     3                    /* the rows cycle 0-3 ... */
#define PANEL_ROWS_LAST_TURN 4                   /* ... and 0-4 on the last turn */

extern int16_t click_refused;                    /* $2AEE0: a board click the loop refused, beeped at the next pass */
#define SHOOTER_CURSOR_MODE 1                    /* mode_cursor_shapes[1]: a shooter picked */
#define TARGET_CURSOR_MODE  3                    /* ...[3]: a target picked */
#define FIRE_MARK_LAST_FRAME 2
extern const int16_t fire_mark_dy[FIRE_MARK_LAST_FRAME + 1];   /* $28EF6: per frame, the target marks' bob */
#define FIRE_VICTIM_FRAMES  5                    /* the shot's victim is drawn under the flash's first frames */
extern const char time_out_text[];               /* $13806: "TIME OUT", in TEXT */
extern const int16_t tide_water_level[TIDES];    /* $296C6: per tide, its water level */
extern const char penalty_text[];                /* $10880: "PENALTY", in TEXT */
#define UNIT_RECORD_BYTES   (1u << UNIT_RECORD_SHIFT)
#define HEX_CENTRE          15                   /* a hex's centre from its corner, pixels */
#define HEX_ROW_SHIFT       5                    /* a view row is 32 pixels across ... */
#define HEX_HALF_WIDTH      16                   /* ... an odd column half a hex over */
#define HEX_COL_PIXELS      24                   /* a view column is 24 pixels down */
#define PATH_POINTER_DY     4
#define VIEW_COLS_AHEAD     8                    /* the view's last column, from its first */

void human_turn_loop(int16_t x, int16_t y);                                           /* $11C72 */
void human_turn(int16_t base_points, int16_t x, int16_t y);                           /* $108DC */
void play_turn(int16_t base_points);                                                  /* $105E2 */

#endif
