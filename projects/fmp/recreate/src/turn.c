/* The human player's turn (FMP batch 118+): human_turn_loop $11C72, the board loop a human plays a turn in, and
 * human_turn $108DC and play_turn $105E2 above it. */
#include "machine.h"
#include "sched.h"
#include "fmp.h"
#include "frame.h"
#include "misc.h"
#include "players.h"
#include "panels.h"
#include "cargo.h"
#include "sound.h"
#include "sprites.h"
#include "text.h"
#include "gfx.h"
#include "hex.h"
#include "board_view.h"
#include "units.h"
#include "crt0.h"
#include "cursor.h"
#include "ai_script.h"
#include "menu.h"
#include "screen.h"
#include "tos.h"
#include "turn.h"
#include "regs.h"

/* human_turn_loop's own busy-waits: a key's release (LAST_KEY) after the key's action, each at the instruction
 * re-reading it; the take-off refusal's two sounds and its wait for a press; the time-out sound */
#define TERRAIN_KEY_UP_PC       0x11d74u
#define PATH_KEY_UP_PC          0x11d88u
#define LOAD_KEY_UP_PC          0x11dacu
#define FIRE_KEY_UP_PC          0x11e06u
#define CAPTURE_KEY_UP_PC       0x11e1cu
#define INFO_KEY_UP_PC          0x11e32u
#define FREE_KEY_UP_PC          0x11e56u
#define STEP_KEY_UP_PC          0x11edeu
#define FREE_BUTTON_KEY_UP_PC   0x122c4u
#define TAKE_OFF_BEEP_WAIT_PC   0x1318cu
#define TAKE_OFF_BEEP2_WAIT_PC  0x1319au
#define TAKE_OFF_BUTTONS_PC     0x131a8u
#define TAKE_OFF_KEY_PC         0x131aeu
#define TIME_OUT_WAIT_PC        0x137d0u

/* the locals the loop hands down by address, in one carved frame block (frame.h) */
/* (names.txt's drag_dx / drag_active / drag_dy for -0x24 / -0x22 / -0x20 are context guesses: they are these three) */
#define TL_PANEL_Y      0x0   /* word: the selected unit's panel corner, y ... (handle_*_click's panel refs) */
#define TL_PANEL_X      0x2   /* ... and x */
#define TL_SCROLL       0x4   /* word: the panel's list scroll */
#define TL_ROW          0x6   /* words: the hex under the pointer (screen_to_hex / unit_at_screen) */
#define TL_COL          0x8
#define TL_ROW2         0xa   /* words: the path's candidate hex, mode 0 */
#define TL_COL2         0xc
#define TL_STEP_ROW     0xe   /* words: a hex stepped from (hex_step) */
#define TL_STEP_COL     0x10
#define TL_REDRAW       0x12  /* word: the view moved, draw_terrain redraws it in full (check_fire_* set it too) */
#define TL_CAPTURER     0x14  /* word: the slot count_*_combat_units names */
#define TL_FRAME_BYTES  0x16

struct turn_loop {
    uint8_t *image;
    uint32_t frame;
    int16_t x, y;                 /* the pointer on the board (MOUSE_X/Y + the board scroll), kept across passes */
    int16_t animate;              /* the move is carried out at once (a left click), not stepped */
    int16_t move_mask;            /* the hex_flags bits that bar the selected unit's move */
    int16_t saved_x, saved_y;     /* where the pointer goes back to when a path step is refused */
    int16_t target_no, target2_no, shooter_no, shooter2_no;   /* mode 3's picks */
    int16_t target_col, target_row, target2_col, target2_row;
    int16_t mark_frame;           /* the target marks' bob, 0-2 */
};

static int16_t frame_word(const struct turn_loop *t, uint32_t offset)
{
    return (int16_t)be16(t->image + t->frame + offset);
}
static void set_frame_word(struct turn_loop *t, uint32_t offset, int16_t v)
{
    wr16(t->image + t->frame + offset, (uint16_t)v);
}
static int16_t word_at(const uint8_t *image, uint32_t addr)
{
    return (int16_t)be16(image + addr);
}
static void set_word(uint8_t *image, uint32_t addr, int16_t v)
{
    wr16(image + addr, (uint16_t)v);
}
static int16_t player(const uint8_t *image)
{
    return word_at(image, CURRENT_PLAYER);
}
static int16_t others_bits(const uint8_t *image)
{
    return word_at(image, OTHER_PLAYERS_BITS + (uint32_t)((int32_t)player(image) * 2));
}
static int16_t barred_bits(const uint8_t *image, uint8_t type)
{
    return word_at(image, TYPE_BARRED_HEX_FLAGS + 2u * type);
}
/* a move mask for a unit of `type`: its barred bits, the other players' zones, the units */
static int16_t type_move_mask(const uint8_t *image, uint8_t type)
{
    return (int16_t)(barred_bits(image, type) | others_bits(image) | HEX_OCCUPIED);
}
static int16_t selected(const uint8_t *image)
{
    return word_at(image, SELECTED_UNIT);
}
static int16_t mode(const uint8_t *image)
{
    return word_at(image, ACTION_MODE);
}
static int16_t unit_col(const uint8_t *image, uint32_t unit)
{
    return (int8_t)image[unit + UNIT_COL];
}
static int16_t unit_row(const uint8_t *image, uint32_t unit)
{
    return (int8_t)image[unit + UNIT_ROW];
}

/* wait_select_released, its polls counted at poll_select_input's site. A spent cap voids the case and is not
 * looked at here: the pass's own next poll gives up too, and the loop returns there */
static void select_released(uint8_t *image)
{
    (void)select_released_polled(image);
}

static int key_up(uint8_t *image, uint32_t site)
{
    return sched_wait8(image, LAST_KEY, 0, site);
}

/* SAMPLE_PLAYING read at `site` until it is 0; 0 when the kit's cap ran out */
static int sample_done(uint8_t *image, uint32_t site)
{
    uint16_t playing;
    do
        if (!sched_poll16(image, SAMPLE_PLAYING, site, &playing))
            return 0;
    while (playing);
    return 1;
}

/* the unit under the pointer (its hex in the frame's col / row), 0 for none */
static int16_t clicked_unit(struct turn_loop *t)
{
    return (int16_t)unit_at_screen(t->image, t->x, t->y, t->frame + TL_COL, t->frame + TL_ROW, word_at(t->image, VIEW_COL));
}

static void pointer_hex(struct turn_loop *t, uint32_t col_at, uint32_t row_at)
{
    screen_to_hex(t->image, t->x, t->y, t->frame + col_at, t->frame + row_at, word_at(t->image, VIEW_COL));
}

/* a unit number the board click may act on: a unit, not ore or nothing */
static int is_unit(int16_t clicked)
{
    return clicked != 0 && clicked < ORE_FIRST;
}

/* the current player's unit, not stuck, neither an astronef nor a turret: one that may move */
static int free_mover(const uint8_t *image, uint32_t unit)
{
    return image[unit + UNIT_OWNER] == player(image) && !(image[unit + UNIT_FLAGS] & FLAG_STUCK)
        && image[unit + UNIT_TYPE] != ASTRONEF && image[unit + UNIT_TYPE] != TURRET;
}

static void refuse(uint8_t *image)
{
    set_word(image, CLICK_REFUSED, 1);
}
static void accept(uint8_t *image)
{
    set_word(image, CLICK_REFUSED, 0);
}

/* fire mode (F9, keypad 9, panel button 4): the selection dropped, the picks cleared. The original first clears the
 * selection only for a unit that cannot fire (above a turret, or no shots), then clears it anyway. */
static void begin_fire_mode(struct turn_loop *t)
{
    end_unit_action(t->image);
    set_word(t->image, SELECTED_UNIT, 0);
    set_action_mode(t->image, MODE_FIRE);
    t->target_no = 0, t->target2_no = 0, t->shooter2_no = 0;
}

/* load / unload mode (F8, keypad 8, panel button 3) */
static void begin_load_mode(uint8_t *image)
{
    set_word(image, SELECTED_UNIT, 0);
    set_action_mode(image, MODE_MOVE);
}

/* the selected unit's panel cleared to its corner and shown; its rects kept */
static void open_unit_panel(struct turn_loop *t, int16_t unit_no, uint32_t unit)
{
    set_word(t->image, SELECTED_UNIT, unit_no);
    set_frame_word(t, TL_PANEL_Y, 0);
    set_frame_word(t, TL_PANEL_X, 0);
    set_frame_word(t, TL_SCROLL, 0);
    wr32(t->image + UNIT_PANEL_RECTS_PTR, show_unit_info(t->image, frame_word(t, TL_PANEL_X), frame_word(t, TL_PANEL_Y), unit));
    accept(t->image);
}

/* Backspace: the view and the pointer brought to the planned path's last hex (mode 0, a path under way) */
static void recentre_on_path(struct turn_loop *t)
{
    uint8_t *image = t->image;
    int16_t last = (int16_t)(word_at(image, PENDING_MOVE_COST) - 1);
    if (!selected(image) || mode(image) != MODE_PATH || word_at(image, PENDING_MOVE_COST) <= 0)
        return;
    int16_t col = image[PATH_COLS + (uint32_t)(int32_t)last], row = image[PATH_ROWS + (uint32_t)(int32_t)last];
    if (col > word_at(image, VIEW_COL) + VIEW_COLS_AHEAD) {
        set_word(image, VIEW_COL, (int16_t)(col - VIEW_COLS_AHEAD));
        set_frame_word(t, TL_REDRAW, 1);
    }
    if (col < word_at(image, VIEW_COL)) {
        set_word(image, VIEW_COL, col);
        set_frame_word(t, TL_REDRAW, 1);
    }
    /* the view's last row from its first: an even column draws VIEW_ROWS_EVEN hexes (rows 0-9), an odd one one more */
    int16_t last_row = (col & 1) ? VIEW_ROWS_EVEN : VIEW_ROWS_EVEN - 1;
    if (row > word_at(image, VIEW_ROW) + last_row) {
        set_word(image, VIEW_ROW, (int16_t)(row - last_row));
        set_frame_word(t, TL_REDRAW, 1);
    }
    if (row < word_at(image, VIEW_ROW)) {
        set_word(image, VIEW_ROW, row);
        set_frame_word(t, TL_REDRAW, 1);
    }
    set_word(image, MOUSE_X, (int16_t)(hex_screen_x(image, col, row) + HEX_CENTRE - word_at(image, BOARD_SCROLL_X)));
    set_word(image, MOUSE_Y, (int16_t)(hex_screen_y(image, col) + HEX_CENTRE - word_at(image, BOARD_SCROLL_Y)));
}

enum next { NEXT_CLICK, NEXT_DRAW, NEXT_PANEL_ROWS, NEXT_UNIT_PANEL, NEXT_TRANSPORTER, NEXT_VOID };

/* the pass's key (LAST_KEY): what it does, and where the pass goes on (the board click, or straight to the drawing) */
static enum next turn_key(struct turn_loop *t, uint8_t key)
{
    uint8_t *image = t->image;
    uint32_t site = 0;
    switch (key) {
    case SCANCODE_ESC:
        end_unit_action(image);
        set_word(image, SELECTED_UNIT, 0);
        set_word(image, PENDING_MOVE_COST, 0);
        set_action_mode(image, mode(image));
        break;
    case SCANCODE_1: case SCANCODE_1 + 1: case SCANCODE_1 + 2: case SCANCODE_1 + 3: case SCANCODE_1 + 4: case SCANCODE_1 + 5:
        move_mouse_one_hex(image, (int16_t)(key - SCANCODE_1));
        site = STEP_KEY_UP_PC;
        break;
    case SCANCODE_BACKSPACE:
        recentre_on_path(t);
        break;
    case SCANCODE_Q:                             /* both ways: Q scrolls down and then up */
        set_word(image, LIST_FORCE_SCROLL_DOWN, 1);
        /* falls through */
    case SCANCODE_W:
        set_word(image, LIST_FORCE_SCROLL_UP, 1);
        if (selected(image) && mode(image) == MODE_INFORMATION)
            return NEXT_UNIT_PANEL;
        if (selected(image) && mode(image) == MODE_MOVE)
            return NEXT_TRANSPORTER;
        break;
    case SCANCODE_E:
        deselect_unit(image, MODE_MOUNTAIN);
        break;
    case SCANCODE_S:
        save_game_dialog(image);
        break;
    case SCANCODE_D:
        propose_alliance(image);
        break;
    case SCANCODE_J:
        if ((uint16_t)ask_robot_takeover(image)) {
            set_frame_word(t, TL_REDRAW, 1);
            return NEXT_DRAW;
        }
        break;
    case SCANCODE_TIDE:
        tide_forecast_screen(image);
        break;
    case SCANCODE_LSHIFT: case SCANCODE_RSHIFT:
        t->x = (int16_t)(word_at(image, MOUSE_X) + word_at(image, BOARD_SCROLL_X));
        t->y = (int16_t)(word_at(image, MOUSE_Y) + word_at(image, BOARD_SCROLL_Y));
        pointer_hex(t, TL_COL, TL_ROW);
        show_hex_terrain(image, frame_word(t, TL_COL), frame_word(t, TL_ROW));
        site = TERRAIN_KEY_UP_PC;
        break;
    case SCANCODE_SPACE:
        if (word_at(image, TURN_NUMBER) == LAST_TURN) {
            deselect_unit(image, MODE_TAKE_OFF);
            set_word(image, SELECTED_UNIT, 0);
            select_released(image);
        }
        break;
    case SCANCODE_F1: case SCANCODE_KEYPAD_1:
        deselect_unit(image, MODE_REBUILD);
        break;
    case SCANCODE_F3: case SCANCODE_KEYPAD_3:
        deselect_unit(image, MODE_FREE_STUCK);
        site = FREE_KEY_UP_PC;
        break;
    case SCANCODE_F4: case SCANCODE_KEYPAD_4:
        deselect_unit(image, MODE_CAPTURE);
        site = CAPTURE_KEY_UP_PC;
        break;
    case SCANCODE_F5: case SCANCODE_KEYPAD_5:
        deselect_unit(image, MODE_INFORMATION);
        site = INFO_KEY_UP_PC;
        break;
    case SCANCODE_F7: case SCANCODE_KEYPAD_7:
        deselect_unit(image, MODE_PATH);
        site = PATH_KEY_UP_PC;
        break;
    case SCANCODE_F8: case SCANCODE_KEYPAD_8:
        if (mode(image) != MODE_MOVE)
            begin_load_mode(image);
        site = LOAD_KEY_UP_PC;
        break;
    case SCANCODE_F9: case SCANCODE_KEYPAD_9:
        if (word_at(image, FIRE_ACTIVE))
            break;
        begin_fire_mode(t);
        site = FIRE_KEY_UP_PC;
        break;
    case SCANCODE_KEYPAD_PLUS:
        if (word_at(image, STATUS_PANEL_SHOWN))
            return NEXT_PANEL_ROWS;
        break;
    }
    if (site && !key_up(image, site))
        return NEXT_VOID;
    return NEXT_CLICK;
}

/* ---- the board click (poll_select_input answering 2), mode by mode ---- */

/* mode 0, the path's end: the selected unit moved along it (a barge by ai_move_barge), its cost paid */
static void carry_out_path(struct turn_loop *t)
{
    uint8_t *image = t->image;
    uint32_t unit = unit_record(image, selected(image));
    if (image[unit + UNIT_TYPE] == BARGE)
        ai_move_barge(image, unit, selected(image), word_at(image, PENDING_MOVE_COST), t->animate, PATH_COLS, PATH_ROWS);
    else
        ai_move_unit_along(image, unit, selected(image), word_at(image, PENDING_MOVE_COST), t->animate, PATH_COLS, PATH_ROWS);
    t->animate = 0;
    set_word(image, ACTION_POINTS, (int16_t)(word_at(image, ACTION_POINTS) - word_at(image, PENDING_MOVE_COST)));
    set_word(image, SELECTED_UNIT, 0);
    apply_tide_to_board(image);
    set_word(image, PENDING_MOVE_COST, 0);
    select_released(image);
}

/* mode 0: the first click picks a unit that may move (a crab carrying a super tank takes the super tank's mask) and
 * starts the path at its hex; with one picked, the path is carried out */
static void click_path(struct turn_loop *t)
{
    uint8_t *image = t->image;
    if (selected(image)) {
        carry_out_path(t);
        return;
    }
    int16_t clicked = clicked_unit(t);
    if (is_unit(clicked)) {
        refuse(image);
        uint32_t unit = unit_record(image, clicked);
        if (free_mover(image, unit)) {
            set_word(image, SELECTED_UNIT, clicked);
            accept(image);
            t->move_mask = type_move_mask(image, image[unit + UNIT_TYPE]);
            if (image[unit + UNIT_TYPE] == CRAB
                && (image[unit_record(image, image[unit + UNIT_CARGO]) + UNIT_TYPE] == SUPER_TANK
                    || image[unit_record(image, image[unit + UNIT_CARGO + 1]) + UNIT_TYPE] == SUPER_TANK))
                t->move_mask = type_move_mask(image, SUPER_TANK);   /* a crab carrying a super tank moves as one */
        }
    }
    t->saved_x = t->x, t->saved_y = t->y;
    set_word(image, PENDING_MOVE_COST, 0);
    image[PATH_COLS] = (uint8_t)frame_word(t, TL_COL);
    image[PATH_ROWS] = (uint8_t)frame_word(t, TL_ROW);
    select_released(image);
}

/* mode 1 with a unit picked: its panel takes the click */
static void unit_panel_click(struct turn_loop *t)
{
    set_word(t->image, SELECTED_UNIT, handle_unit_panel_click(t->image, selected(t->image), t->frame + TL_PANEL_X,
                                                              t->frame + TL_PANEL_Y, t->frame + TL_SCROLL, t->x, t->y));
}

/* mode 1: a unit's information panel (not a destroyed turret's) */
static void click_information(struct turn_loop *t)
{
    uint8_t *image = t->image;
    if (selected(image))
        unit_panel_click(t);
    else {
        int16_t clicked = clicked_unit(t);
        if (is_unit(clicked)) {
            refuse(image);
            uint32_t unit = unit_record(image, clicked);
            set_word(image, STATUS_PANEL_SHOWN, 1);
            if (!(image[unit + UNIT_TYPE] == TURRET && (image[unit + UNIT_FLAGS] & FLAG_DESTROYED)))
                open_unit_panel(t, clicked, unit);
        }
    }
    select_released(image);
}

/* mode 2 with a transporter picked: its panel takes the click, by type (`locked`: the left button's variant) */
static void transporter_click(struct turn_loop *t, int16_t locked)
{
    uint8_t *image = t->image;
    uint32_t px = t->frame + TL_PANEL_X, py = t->frame + TL_PANEL_Y;
    switch (image[unit_record(image, selected(image)) + UNIT_TYPE]) {
    case CRAB:
        if (!locked)
            handle_crab_click(image, SELECTED_UNIT, CARRIED_ITEM, px, py, t->x, t->y);
        break;
    case LAYER:
        if (!locked)
            handle_layer_click(image, SELECTED_UNIT, CARRIED_ITEM, px, py, t->x, t->y);
        break;
    case BARGE:
        handle_barge_click(image, SELECTED_UNIT, CARRIED_ITEM, px, py, t->x, t->y, locked);
        break;
    case ASTRONEF:
        handle_astronef_click(image, SELECTED_UNIT, CARRIED_ITEM, t->frame + TL_SCROLL, px, py, t->x, t->y, locked);
        break;
    }
}

/* mode 2: a transporter of the player's, not stuck, picked (a turret stands for its astronef) and its panel opened */
static void click_load(struct turn_loop *t)
{
    uint8_t *image = t->image;
    if (selected(image)) {
        transporter_click(t, 0);
        select_released(image);
        return;
    }
    int16_t clicked = clicked_unit(t);
    if (!is_unit(clicked))
        return;
    refuse(image);
    uint32_t unit = unit_record(image, clicked);
    uint8_t type = image[unit + UNIT_TYPE];
    if (image[unit + UNIT_OWNER] == player(image) && !(image[unit + UNIT_FLAGS] & FLAG_STUCK)
        && (type == CRAB || type == LAYER || type == BARGE || type == ASTRONEF || type == TURRET)) {
        set_word(image, STATUS_PANEL_SHOWN, 1);
        if (type == TURRET) {
            clicked = word_at(image, PLAYER_ASTRONEF + 2u * image[unit + UNIT_SLOT]);
            unit = unit_record(image, clicked);
        }
        open_unit_panel(t, clicked, unit);
    }
    select_released(image);
}

/* mode 3's target under the pointer: the unit there, or the pontoon's item when the hex carries one and the unit is
 * none, ore, or not the player's */
static int16_t fire_target(struct turn_loop *t)
{
    uint8_t *image = t->image;
    int16_t clicked = clicked_unit(t);
    uint32_t cell = be32(image + PONTOON_MAP_PTR)
                  + (uint32_t)((int32_t)frame_word(t, TL_COL) * BOARD_ROWS + frame_word(t, TL_ROW));
    if (image[cell] && (clicked >= ORE_FIRST || clicked == 0 || image[unit_record(image, clicked) + UNIT_OWNER] != player(image)))
        clicked = image[cell];
    return clicked;
}

/* mode 3: a ready shooter, then the target (the shooter turns to it), then a second target or the second shooter;
 * with both shooters, check_fire_pair / check_fire_single and the shot */
static void click_fire(struct turn_loop *t)
{
    uint8_t *image = t->image;
    if (word_at(image, FIRE_ACTIVE))
        return;
    pointer_hex(t, TL_COL, TL_ROW);
    if (!selected(image)) {
        refuse(image);
        set_word(image, SELECTED_UNIT, ready_shooter(image, clicked_unit(t), 1));
        if (selected(image)) {
            set_mouse_cursor_shape(image, CURSOR_SHAPE_CUSTOM, be32(image + SHOOTER_CURSOR));
            t->shooter_no = selected(image);
            accept(image);
        }
    } else if (!t->target_no) {
        refuse(image);
        int16_t clicked = fire_target(t), col = frame_word(t, TL_COL), row = frame_word(t, TL_ROW);
        if ((uint16_t)can_fire_at(image, clicked, selected(image), col, row, 1)) {
            t->target_no = clicked, t->target_col = col, t->target_row = row;
            set_mouse_cursor_shape(image, CURSOR_SHAPE_CUSTOM, be32(image + TARGET_CURSOR));
            uint32_t unit = unit_record(image, selected(image));
            image[unit + UNIT_FACING] = (uint8_t)ring_direction(image, unit_col(image, unit), unit_row(image, unit),
                                                                t->target_col, t->target_row);
            accept(image);
            sfx_07(image);
        }
    } else {
        if (!t->target2_no && !t->shooter2_no) {
            int16_t clicked = fire_target(t), col = frame_word(t, TL_COL), row = frame_word(t, TL_ROW);
            if ((col != t->target_col || row != t->target_row) && (uint16_t)can_fire_at(image, clicked, selected(image), col, row, 2))
                t->target2_no = clicked, t->target2_col = col, t->target2_row = row;
        }
        if (!t->shooter2_no) {
            int16_t clicked = clicked_unit(t);
            if (clicked != t->shooter_no)
                t->shooter2_no = ready_shooter(image, clicked, t->target2_no ? 2 : 1);
        } else {
            uint32_t redraw = t->frame + TL_REDRAW;
            int16_t ok = t->target2_no
                ? check_fire_pair(image, t->target_no, t->target2_no, t->shooter_no, t->shooter2_no, t->x, t->y, t->target_col,
                                  t->target_row, t->target2_col, t->target2_row, redraw)
                : check_fire_single(image, t->target_no, t->shooter_no, t->shooter2_no, t->x, t->y, t->target_col,
                                    t->target_row, redraw);
            if (ok) {
                fire_at_target(image, t->target_no, t->shooter_no, t->shooter2_no, t->target_col, t->target_row);
                set_action_mode(image, MODE_PATH);
                set_word(image, SELECTED_UNIT, 0);
            }
        }
    }
    select_released(image);
}

/* mode 4, 1 point: the player's free combat unit next to an enemy astronef with no turret left captures it; an enemy
 * unit (not a turret or astronef) outside the other players' zones (both hexes of a barge) changes owner when two of
 * the player's combat units stand next to it */
static void click_capture(struct turn_loop *t)
{
    uint8_t *image = t->image;
    int16_t clicked = clicked_unit(t);
    set_word(image, SELECTED_UNIT, 0);
    if (!is_unit(clicked))
        return;
    refuse(image);
    if (word_at(image, ACTION_POINTS) < CAPTURE_COST)
        return;
    uint32_t unit = unit_record(image, clicked);
    uint8_t type = image[unit + UNIT_TYPE];
    int16_t me = player(image), col = frame_word(t, TL_COL), row = frame_word(t, TL_ROW);
    if (image[unit + UNIT_OWNER] == me) {
        if (image[unit + UNIT_FLAGS] & FLAG_STUCK || type > TURRET)
            return;
        int16_t astronef_no = find_capturable_astronef(image, col, row);
        if (!astronef_no)
            return;
        uint32_t astronef = unit_record(image, astronef_no);
        if (image[astronef + UNIT_OWNER] != me) {
            accept(image);
            capture_astronef(image, unit, me, image[astronef + UNIT_SLOT]);
        }
        return;
    }
    if (type != TURRET && type != ASTRONEF) {
        uint32_t capturer = t->frame + TL_CAPTURER;
        int16_t others = others_bits(image);
        if (type == BARGE) {
            int16_t col2 = (int8_t)image[unit + UNIT_COL2], row2 = (int8_t)image[unit + UNIT_ROW2];
            if ((uint16_t)hex_flags_clear(image, unit_col(image, unit), unit_row(image, unit), others)
                && (uint16_t)hex_flags_clear(image, col2, row2, others)
                && count_combat_units_next_to_pair(image, me, unit_col(image, unit), unit_row(image, unit), col2, row2, capturer) >= 2)
                set_word(image, SELECTED_UNIT, 1);
        } else if ((uint16_t)hex_flags_clear(image, col, row, others) && count_adjacent_combat_units(image, me, col, row, capturer) >= 2)
            set_word(image, SELECTED_UNIT, 1);
    }
    if (!selected(image))
        return;
    sfx_02(image);
    change_unit_owner(image, unit, me, frame_word(t, TL_CAPTURER));
    set_word(image, ACTION_POINTS, (int16_t)(word_at(image, ACTION_POINTS) - CAPTURE_COST));
    set_action_mode(image, MODE_PATH);
    set_word(image, SELECTED_UNIT, 0);
    accept(image);
    select_released(image);
}

/* mode 5, 2 points: one of the player's rebuildable turrets outside the other players' zones is free again and
 * counts again in its astronef's turrets */
static void click_rebuild(struct turn_loop *t)
{
    uint8_t *image = t->image;
    int16_t clicked = clicked_unit(t);
    if (!is_unit(clicked))
        return;
    refuse(image);
    if (word_at(image, ACTION_POINTS) < REBUILD_COST)
        return;
    uint32_t unit = unit_record(image, clicked);
    if (image[unit + UNIT_OWNER] == player(image) && image[unit + UNIT_TYPE] == TURRET && (image[unit + UNIT_FLAGS] & FLAG_REBUILDABLE)
        && (uint16_t)hex_flags_clear(image, unit_col(image, unit), unit_row(image, unit), others_bits(image))) {
        image[unit + UNIT_FLAGS] = FLAG_FREE;
        uint32_t left = TURRETS_LEFT + 2u * image[unit + UNIT_SLOT];
        set_word(image, left, (int16_t)(word_at(image, left) + 1));
        set_word(image, ACTION_POINTS, (int16_t)(word_at(image, ACTION_POINTS) - REBUILD_COST));
        accept(image);
    }
}

/* modes 6 and 7, 1 point: the selected unit stepped onto the hex under the pointer, and the turn goes on in mode 0 */
static void step_selected_unit(struct turn_loop *t)
{
    uint8_t *image = t->image;
    uint32_t unit = unit_record(image, selected(image)), map = be32(image + UNIT_MAP_PTR);
    int16_t col = frame_word(t, TL_COL), row = frame_word(t, TL_ROW);
    image[map + (uint32_t)((int32_t)unit_col(image, unit) * BOARD_ROWS + unit_row(image, unit))] = 0;
    image[map + (uint32_t)((int32_t)col * BOARD_ROWS + row)] = (uint8_t)selected(image);
    image[unit + UNIT_COL] = (uint8_t)col;
    image[unit + UNIT_ROW] = (uint8_t)row;
    set_word(image, SELECTED_UNIT, 0);
    apply_tide_to_board(image);
    set_word(image, ACTION_POINTS, (int16_t)(word_at(image, ACTION_POINTS) - STEP_COST));
    set_action_mode(image, MODE_PATH);
    update_unit_stuck_flags(image, player(image));
    accept(image);
    select_released(image);
}

/* the selected unit's neighbour under the pointer, clear of the move mask */
static int pointer_step_open(struct turn_loop *t)
{
    uint8_t *image = t->image;
    uint32_t unit = unit_record(image, selected(image));
    int16_t col = frame_word(t, TL_COL), row = frame_word(t, TL_ROW);
    return (uint16_t)hexes_adjacent(image, col, row, unit_col(image, unit), unit_row(image, unit))
        && (uint16_t)hex_flags_clear(image, col, row, t->move_mask);
}

/* mode 6: the selected unit steps onto an adjacent mountain or reef hex (terrain class 3 or 4 of the normal map) that
 * only the other players' zones may block, whatever its own terrain mask */
static void click_mountain(struct turn_loop *t)
{
    uint8_t *image = t->image;
    if (!selected(image)) {
        if (word_at(image, ACTION_POINTS) < STEP_COST)
            return;
        int16_t clicked = clicked_unit(t);
        if (!is_unit(clicked))
            return;
        refuse(image);
        if (free_mover(image, unit_record(image, clicked))) {
            set_word(image, SELECTED_UNIT, clicked);
            t->move_mask = (int16_t)(others_bits(image) | HEX_OCCUPIED);
            accept(image);
        }
        return;
    }
    refuse(image);
    pointer_hex(t, TL_COL, TL_ROW);
    if (!pointer_step_open(t))
        return;
    int16_t col = frame_word(t, TL_COL), row = frame_word(t, TL_ROW);
    int16_t class = (int16_t)terrain_class(image, image[be32(image + MAP_NORMAL_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)]);
    if (class == TERRAIN_REEF || class == TERRAIN_MOUNTAIN)
        step_selected_unit(t);
}

/* a stuck unit's move mask: its type's */
static int16_t stuck_mask(const uint8_t *image, uint32_t unit)
{
    return type_move_mask(image, image[unit + UNIT_TYPE]);
}

/* mode 7: a stuck unit whose hex suits its terrain but lies in another player's zone, with a free neighbouring hex,
 * picked; then it steps to the neighbour under the pointer */
static void click_free_stuck(struct turn_loop *t)
{
    uint8_t *image = t->image;
    if (selected(image)) {
        pointer_hex(t, TL_COL, TL_ROW);
        t->move_mask = stuck_mask(image, unit_record(image, selected(image)));
        if (pointer_step_open(t)) {
            step_selected_unit(t);
            return;
        }
        select_released(image);
        return;
    }
    int16_t clicked = clicked_unit(t);
    if (is_unit(clicked)) {
        refuse(image);
        if (word_at(image, ACTION_POINTS) < STEP_COST)
            return;
        uint32_t unit = unit_record(image, clicked);
        uint8_t type = image[unit + UNIT_TYPE];
        int16_t col = unit_col(image, unit), row = unit_row(image, unit);
        if (image[unit + UNIT_OWNER] == player(image) && type != ASTRONEF && type != TURRET && (image[unit + UNIT_FLAGS] & FLAG_STUCK)
            && (uint16_t)hex_flags_clear(image, col, row, barred_bits(image, type))
            && !(uint16_t)hex_flags_clear(image, col, row, others_bits(image))) {
            t->move_mask = stuck_mask(image, unit);
            for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
                set_frame_word(t, TL_STEP_COL, unit_col(image, unit));
                set_frame_word(t, TL_STEP_ROW, unit_row(image, unit));
                if (!(uint16_t)hex_step_on_board(image, frame_word(t, TL_STEP_COL), frame_word(t, TL_STEP_ROW), dir))
                    continue;
                hex_step(image, t->frame + TL_STEP_COL, t->frame + TL_STEP_ROW, dir);
                if ((uint16_t)hex_flags_clear(image, frame_word(t, TL_STEP_COL), frame_word(t, TL_STEP_ROW), t->move_mask)) {
                    set_word(image, SELECTED_UNIT, clicked);
                    accept(image);
                    break;
                }
            }
        }
    }
    select_released(image);
}

/* mode 8: one of the player's astronefs takes off, for 4 - its turrets left points; short of them, two beeps and a
 * wait for any input. 0 when a wait's cap ran out */
static int click_take_off(struct turn_loop *t)
{
    uint8_t *image = t->image;
    refuse(image);
    int16_t clicked = clicked_unit(t);
    if (clicked < ASTRONEF_FIRST || clicked > ASTRONEF_LAST)
        return 1;
    uint32_t unit = unit_record(image, clicked);
    if (image[unit + UNIT_OWNER] != player(image))
        return 1;
    int16_t cost = (int16_t)(TAKE_OFF_BASE_COST - count_turrets_left(image, image[unit + UNIT_SLOT]));
    if (word_at(image, ACTION_POINTS) >= cost) {
        astronef_take_off(image, unit);
        set_word(image, ACTION_POINTS, (int16_t)(word_at(image, ACTION_POINTS) - cost));
        accept(image);
        return 1;
    }
    sfx_12_short_b(image);
    if (!sample_done(image, TAKE_OFF_BEEP_WAIT_PC))
        return 0;
    sfx_12_short(image);
    if (!sample_done(image, TAKE_OFF_BEEP2_WAIT_PC) || !input_released_polled(image))
        return 0;
    uint16_t buttons, key;                       /* each byte the high one of the word read (tst.b) */
    do {
        if (!sched_poll16(image, MOUSE_BUTTONS, TAKE_OFF_BUTTONS_PC, &buttons))
            return 0;
        if (buttons >> 8)
            break;
        if (!sched_poll16(image, LAST_KEY, TAKE_OFF_KEY_PC, &key))
            return 0;
    } while (!(key >> 8));
    return 1;
}

/* panel button 1 or keypad +: one more row of panel buttons responds (four rows on the last turn), wrapping to none;
 * then every button and key released. 0 when the kit's cap ran out */
static int cycle_panel_rows(uint8_t *image)
{
    int16_t rows = (int16_t)(word_at(image, PANEL_BUTTONS_ENABLED) + 1);
    if (word_at(image, TURN_NUMBER) == LAST_TURN)
        rows = (int16_t)(rows % (PANEL_ROWS_LAST_TURN + 1));
    else
        rows &= PANEL_ROWS_MASK;
    set_word(image, PANEL_BUTTONS_ENABLED, rows);
    return input_released_polled(image);
}

static int rows_enabled(const uint8_t *image, int16_t rows)
{
    return word_at(image, PANEL_BUTTONS_ENABLED) >= rows;
}

/* a right click: the status panel's buttons first (the always-live ones, then a row at a time as many rows as
 * respond), else the board, by mode */
static enum next board_click(struct turn_loop *t)
{
    uint8_t *image = t->image;
    int16_t button = find_rect_at(image, t->x, t->y, PANEL_BUTTONS);
    if (button >= 0 && word_at(image, STATUS_PANEL_SHOWN)) {
        switch (button) {
        case PANEL_BUTTON_DRAG:
            drag_status_panel(image, PANEL_X, PANEL_Y, t->x, t->y, frame_word(t, TL_PANEL_X), frame_word(t, TL_PANEL_Y),
                              selected(image), frame_word(t, TL_SCROLL), 0);
            return NEXT_DRAW;
        case PANEL_BUTTON_ROWS:
            return NEXT_PANEL_ROWS;
        case PANEL_BUTTON_LOOK:
            select_released(image);
            if (look_at_board(image))
                set_word(image, TIMER_EVENT, 1);
            set_frame_word(t, TL_REDRAW, 1);
            return NEXT_DRAW;
        }
        if (rows_enabled(image, 1)) {
            switch (button) {
            case PANEL_BUTTON_PATH:
                deselect_unit(image, MODE_PATH);
                return NEXT_DRAW;
            case PANEL_BUTTON_LOAD:
                begin_load_mode(image);
                return NEXT_DRAW;
            case PANEL_BUTTON_FIRE:
                if (word_at(image, FIRE_ACTIVE))
                    break;
                begin_fire_mode(t);
                select_released(image);
                return NEXT_DRAW;
            }
        }
        if (rows_enabled(image, 2)) {
            switch (button) {
            case PANEL_BUTTON_CAPTURE:
                deselect_unit(image, MODE_CAPTURE);
                select_released(image);
                return NEXT_DRAW;
            case PANEL_BUTTON_INFORMATION:
                deselect_unit(image, MODE_INFORMATION);
                select_released(image);
                return NEXT_DRAW;
            case PANEL_BUTTON_OVERVIEW:
                set_mouse_hidden(image, 0);
                CALL_WITH_REG_WORD(fmp_regs.d4, t->x, overview_screen(image));   /* the original's x is in d4 */
                set_frame_word(t, TL_REDRAW, 1);
                select_released(image);
                return NEXT_DRAW;
            }
        }
        if (rows_enabled(image, 3)) {
            switch (button) {
            case PANEL_BUTTON_REBUILD:
                deselect_unit(image, MODE_REBUILD);
                return NEXT_DRAW;
            case PANEL_BUTTON_GRID:
                image[GAME_SETTING_B + 1] ^= 1;
                set_frame_word(t, TL_REDRAW, 1);
                select_released(image);
                return NEXT_DRAW;
            case PANEL_BUTTON_FREE_STUCK:
                deselect_unit(image, MODE_FREE_STUCK);
                return key_up(image, FREE_BUTTON_KEY_UP_PC) ? NEXT_DRAW : NEXT_VOID;
            }
        }
        if (word_at(image, PANEL_BUTTONS_ENABLED) == PANEL_ROWS_LAST_TURN && button == PANEL_BUTTON_TAKE_OFF) {
            deselect_unit(image, MODE_TAKE_OFF);
            set_word(image, SELECTED_UNIT, 0);
            select_released(image);
            return NEXT_DRAW;
        }
    }
    switch (mode(image)) {
    case MODE_PATH:         click_path(t); break;
    case MODE_INFORMATION:  click_information(t); break;
    case MODE_MOVE:         click_load(t); break;
    case MODE_FIRE:         click_fire(t); break;
    case MODE_CAPTURE:      click_capture(t); break;
    case MODE_REBUILD:      click_rebuild(t); break;
    case MODE_MOUNTAIN:     click_mountain(t); break;
    case MODE_FREE_STUCK:   click_free_stuck(t); break;
    case MODE_TAKE_OFF:     return click_take_off(t) ? NEXT_DRAW : NEXT_VOID;
    }
    return NEXT_DRAW;
}

/* every pass after its key and click: a refused click beeped, then a left click -- mode 0's path carried out at once
 * (and the poll again), or mode 2's barge or astronef panel in its left-button variant. 0 when the kit's cap ran out */
static int left_click(struct turn_loop *t)
{
    uint8_t *image = t->image;
    for (;;) {
        set_word(image, SCROLL_COLS, 0);
        set_word(image, SCROLL_ROWS, 0);
        if (word_at(image, CLICK_REFUSED) && !word_at(image, SAMPLE_PLAYING)) {
            accept(image);
            sfx_3_plus(image, 0);
            select_released(image);
        }
        uint16_t polled;
        if (!select_poll(image, &polled))
            return 0;
        if (polled != SELECT_LEFT)
            return 1;
        if (mode(image) == MODE_PATH && selected(image)) {
            t->animate = 1;
            carry_out_path(t);
            continue;
        }
        if (mode(image) == MODE_MOVE && selected(image)) {
            uint8_t type = image[unit_record(image, selected(image)) + UNIT_TYPE];
            if (type == BARGE || type == ASTRONEF) {
                transporter_click(t, 1);
                select_released(image);
            }
        }
        return 1;
    }
}

/* a refused path step: the pointer back where it was, the scroll undone */
static void snap_back(struct turn_loop *t)
{
    uint8_t *image = t->image;
    set_word(image, MOUSE_X, (int16_t)(t->saved_x - word_at(image, BOARD_SCROLL_X)));
    set_word(image, MOUSE_Y, (int16_t)(t->saved_y - word_at(image, BOARD_SCROLL_Y)));
    set_word(image, VIEW_ROW, (int16_t)(word_at(image, VIEW_ROW) - word_at(image, SCROLL_ROWS)));
    set_word(image, VIEW_COL, (int16_t)(word_at(image, VIEW_COL) - word_at(image, SCROLL_COLS)));
    if (word_at(image, SCROLL_ROWS) || word_at(image, SCROLL_COLS))
        set_frame_word(t, TL_REDRAW, 1);
}

/* mode 0 with a unit picked: the hex under the pointer extends the path by one (a hex further away is reached one
 * step in its direction); back onto the last hex removes it. A blocked hex (the move mask; the path's start excepted)
 * or a path longer than the action points snaps the pointer back. */
static void drag_path(struct turn_loop *t)
{
    uint8_t *image = t->image;
    int16_t stepped = 0;
    pointer_hex(t, TL_COL2, TL_ROW2);
    if (frame_word(t, TL_COL2) == frame_word(t, TL_COL) && frame_word(t, TL_ROW2) == frame_word(t, TL_ROW))
        return;
    if (!(uint16_t)hexes_adjacent(image, frame_word(t, TL_COL2), frame_word(t, TL_ROW2), frame_word(t, TL_COL), frame_word(t, TL_ROW))) {
        set_frame_word(t, TL_STEP_COL, frame_word(t, TL_COL));
        set_frame_word(t, TL_STEP_ROW, frame_word(t, TL_ROW));
        int16_t dir = (int16_t)vector_octant(image, (int16_t)(frame_word(t, TL_ROW2) - frame_word(t, TL_STEP_ROW)),
                                             (int16_t)(frame_word(t, TL_COL2) - frame_word(t, TL_STEP_COL)));
        hex_step(image, t->frame + TL_STEP_COL, t->frame + TL_STEP_ROW, dir);
        set_frame_word(t, TL_COL2, frame_word(t, TL_STEP_COL));
        set_frame_word(t, TL_ROW2, frame_word(t, TL_STEP_ROW));
        stepped = 1;
    }
    int16_t col = frame_word(t, TL_COL2), row = frame_word(t, TL_ROW2), steps = word_at(image, PENDING_MOVE_COST);
    if (!(uint16_t)hex_flags_clear(image, col, row, t->move_mask) && !(image[PATH_COLS] == col && image[PATH_ROWS] == row)) {
        snap_back(t);
        return;
    }
    if (steps > 0 && image[PATH_COLS + (uint32_t)(int32_t)(steps - 1)] == col && image[PATH_ROWS + (uint32_t)(int32_t)(steps - 1)] == row)
        steps--;
    else if (steps < word_at(image, ACTION_POINTS)) {
        steps++;
        image[PATH_COLS + (uint32_t)(int32_t)steps] = (uint8_t)col;
        image[PATH_ROWS + (uint32_t)(int32_t)steps] = (uint8_t)row;
    }
    set_word(image, PENDING_MOVE_COST, steps);
    if (steps > word_at(image, ACTION_POINTS)) {
        snap_back(t);
        return;
    }
    set_frame_word(t, TL_COL, col);
    set_frame_word(t, TL_ROW, row);
    if (!stepped) {
        t->saved_x = t->x, t->saved_y = t->y;
        return;
    }
    int16_t view_cols = (int16_t)(col - word_at(image, VIEW_COL));
    t->saved_x = (int16_t)(((row - word_at(image, VIEW_ROW)) << HEX_ROW_SHIFT) + HEX_HALF_WIDTH);
    if (view_cols & 1)
        t->saved_x = (int16_t)(t->saved_x - HEX_HALF_WIDTH);
    t->saved_y = (int16_t)(view_cols * HEX_COL_PIXELS + PATH_POINTER_DY);
}

/* the target mark at (col, row), bobbing through its three frames */
static void draw_fire_mark(struct turn_loop *t, int16_t col, int16_t row)
{
    uint8_t *image = t->image;
    int16_t y = (int16_t)(hex_screen_y(image, col) + word_at(image, FIRE_MARK_DY + 2u * (uint16_t)t->mark_frame));
    int16_t x = hex_screen_x(image, col, row);
    draw_sprite(image, t->mark_frame, x, y, be32(image + SCREEN_BACK_PTR), be32(image + SPRITE_BANK_2AEEA));
}

/* a shot under way (FIRE_ACTIVE): the victim drawn for its first frames, the flash over it (the record-0 scratch
 * cleared at frame 5), and when the flash has played out the second target's shot is resolved */
static void draw_shot(struct turn_loop *t)
{
    uint8_t *image = t->image;
    uint32_t back = be32(image + SCREEN_BACK_PTR);
    if (!word_at(image, FIRE_STEP))
        sfx_08(image);
    if (word_at(image, FIRE_STEP) < FIRE_VICTIM_FRAMES) {
        int16_t y = hex_screen_y(image, word_at(image, FIRE_VICTIM_COL));
        int16_t x = hex_screen_x(image, word_at(image, FIRE_VICTIM_COL), word_at(image, FIRE_VICTIM_ROW));
        draw_unit_icon(image, word_at(image, FIRE_VICTIM), x, y, back);
    }
    if (word_at(image, FIRE_STEP) >= 0) {
        if (word_at(image, FIRE_STEP) == FIRE_VICTIM_FRAMES)
            crt_memset(image, be32(image + UNIT_TABLE_PTR), UNIT_RECORD_BYTES, 0);
        int16_t y = hex_screen_y(image, word_at(image, FIRE_COL));
        int16_t x = hex_screen_x(image, word_at(image, FIRE_COL), word_at(image, FIRE_ROW));
        draw_sprite(image, word_at(image, FIRE_STEP), x, y, back, be32(image + FLASH_SPRITES));
    }
    set_word(image, FIRE_STEP, (int16_t)(word_at(image, FIRE_STEP) + 1));
    if (word_at(image, FIRE_STEP) < word_at(image, FIRE_TIMER))
        return;
    set_word(image, FIRE_ACTIVE, 0);
    if (t->target2_no) {
        fire_at_target(image, t->target2_no, t->shooter_no, t->shooter2_no, t->target2_col, t->target2_row);
        t->target2_no = 0;
    }
}

enum pass { PASS_ON, PASS_TURN_OVER, PASS_VOID };

/* the pass's drawing: the board (the path and its step numbers in mode 0), the target marks, a shot, the selected
 * unit's panel and the item it carries, the status panel; then the turn's end (the timer, or a look that ended it) or
 * the screens swapped */
static enum pass draw_pass(struct turn_loop *t)
{
    uint8_t *image = t->image;
    set_frame_word(t, TL_REDRAW, (int16_t)(frame_word(t, TL_REDRAW) + edge_scroll(image, t->x, t->y)));
    set_word(image, VIEW_ROW, (int16_t)(word_at(image, VIEW_ROW) + word_at(image, SCROLL_ROWS)));
    set_word(image, VIEW_COL, (int16_t)(word_at(image, VIEW_COL) + word_at(image, SCROLL_COLS)));
    int path = selected(image) && mode(image) == MODE_PATH;
    if (path)
        drag_path(t);
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), word_at(image, VIEW_COL), word_at(image, VIEW_ROW), frame_word(t, TL_REDRAW));
    draw_board_units(image, word_at(image, VIEW_COL), word_at(image, VIEW_ROW));
    if (path)
        draw_path_numbers(image, word_at(image, PENDING_MOVE_COST));
    if (mode(image) == MODE_FIRE && t->target_no) {
        draw_fire_mark(t, t->target_col, t->target_row);
        if (t->target2_no)
            draw_fire_mark(t, t->target2_col, t->target2_row);
        if (++t->mark_frame > FIRE_MARK_LAST_FRAME)
            t->mark_frame = 0;
    }
    if (word_at(image, FIRE_ACTIVE))
        draw_shot(t);
    if ((mode(image) == MODE_MOVE || mode(image) == MODE_INFORMATION) && selected(image)) {
        if (word_at(image, STATUS_PANEL_SHOWN))
            draw_selected_unit_panel(image, frame_word(t, TL_PANEL_X), frame_word(t, TL_PANEL_Y), selected(image), frame_word(t, TL_SCROLL));
        if (word_at(image, CARRIED_ITEM)) {
            set_mouse_hidden(image, 1);
            draw_unit_icon(image, word_at(image, CARRIED_ITEM), (int16_t)(t->x - HEX_CENTRE - word_at(image, BOARD_SCROLL_X)),
                           (int16_t)(t->y - HEX_CENTRE - word_at(image, BOARD_SCROLL_Y)), be32(image + SCREEN_BACK_PTR));
        } else
            set_mouse_hidden(image, 0);
        if (!word_at(image, ACTION_POINTS) && mode(image) == MODE_MOVE) {
            set_action_mode(image, MODE_PATH);
            set_word(image, SELECTED_UNIT, 0);
        }
    }
    if (word_at(image, STATUS_PANEL_SHOWN))
        draw_status_panel(image, word_at(image, PANEL_X), word_at(image, PANEL_Y), 1);
    set_frame_word(t, TL_REDRAW, 0);
    if (!word_at(image, TIMER_EVENT)) {
        swap_screens(image);
        return PASS_ON;
    }
    end_unit_action(image);
    if (word_at(image, TIMER_EVENT) == TIMER_EVENT_EXPIRED) {
        sfx_11(image);
        show_message(image, TIME_OUT_TEXT);
        swap_screens(image);
        if (!sample_done(image, TIME_OUT_WAIT_PC))
            return PASS_VOID;
    } else
        swap_screens(image);
    set_action_mode(image, MODE_PATH);
    set_word(image, SELECTED_UNIT, 0);
    set_word(image, TIMER_EVENT, 0);
    return PASS_TURN_OVER;
}

/* $11C72: the human player's turn, a pass per frame until the turn timer runs out or a look at the board ends it.
 * Each pass: the turn-wide hotkeys (handle_hotkeys), the pass's key (turn_key), the right click on the status panel
 * or the board by mode (board_click), the left click (left_click), the drawing and the end test (draw_pass).
 * `x`, `y`: the pointer's board position as the original keeps it in d4 / d5 across passes; a first pass that skips
 * the click (J answered yes, keypad +) reads them as the caller left them (play_turn: its points and the tide). */
void human_turn_loop(uint8_t *image, int16_t x, int16_t y)
{
    FRAME_ARRAY(frame, TL_FRAME_BYTES);
    struct turn_loop t = {.image = image, .frame = frame, .x = x, .y = y};
    set_word(image, STATUS_PANEL_SHOWN, 1);
    set_frame_word(&t, TL_PANEL_Y, 0);
    set_frame_word(&t, TL_PANEL_X, 0);
    set_frame_word(&t, TL_SCROLL, 0);
    set_word(image, CARRIED_ITEM, 0);
    set_word(image, FIRE_STEP, 0);
    set_word(image, FIRE_ACTIVE, 0);
    set_word(image, PENDING_MOVE_COST, 0);
    redraw_board(image);
    set_mouse_hidden(image, 0);
    set_action_mode(image, MODE_PATH);
    set_word(image, SELECTED_UNIT, 0);
    for (;;) {
        set_word(image, LIST_FORCE_SCROLL_UP, 0);
        set_word(image, LIST_FORCE_SCROLL_DOWN, 0);
        int16_t redraw;
        CALL_WITH_REG_WORD(fmp_regs.d4, t.x, redraw = (int16_t)handle_hotkeys(image));   /* the original's x is in d4 */
        set_frame_word(&t, TL_REDRAW, redraw);
        enum next next = turn_key(&t, image[LAST_KEY]);
        if (next == NEXT_CLICK) {
            t.x = (int16_t)(word_at(image, MOUSE_X) + word_at(image, BOARD_SCROLL_X));
            t.y = (int16_t)(word_at(image, MOUSE_Y) + word_at(image, BOARD_SCROLL_Y));
            uint16_t polled;
            if (!select_poll(image, &polled))
                return;
            next = polled == SELECT_RIGHT ? board_click(&t) : NEXT_DRAW;
        }
        if (next == NEXT_PANEL_ROWS)
            next = cycle_panel_rows(image) ? NEXT_DRAW : NEXT_VOID;
        else if (next == NEXT_UNIT_PANEL) {
            unit_panel_click(&t);
            select_released(image);
        } else if (next == NEXT_TRANSPORTER) {
            transporter_click(&t, 0);
            select_released(image);
        }
        if (next == NEXT_VOID || !left_click(&t))
            return;
        if (draw_pass(&t) != PASS_ON)
            return;
    }
}

/* $108DC: a human player's turn: the stuck flags refreshed, the turn's action points (start_turn_points), the board
 * loop, what is left banked (bank_turn_points). `x`, `y`: play_turn's d4 / d5, which this routine never touches and
 * human_turn_loop reads as its pointer position. */
void human_turn(uint8_t *image, int16_t base_points, int16_t x, int16_t y)
{
    update_unit_stuck_flags(image, (int16_t)be16(image + CURRENT_PLAYER));
    start_turn_points(image, base_points);
    human_turn_loop(image, x, y);
    bank_turn_points(image);
}

/* play_turn's tide: the water level of each tide (a word per TIDE value), the higher one rising */
#define TIDE_WATER_LEVEL    FMP_ADDR(0x296c6u)
#define PENALTY_TEXT        FMP_ADDR(0x10880u)   /* "PENALTY" */
#define PENALTY_POINTS      5                    /* a mountain-tank breach's cost to the turn's base points */

/* the players 1..NUM_PLAYERS in CURRENT_PLAYER, as play_turn's loops step it (it is left one past the last) */
#define FOR_EACH_PLAYER(image) \
    for (set_word(image, CURRENT_PLAYER, 1); (int16_t)be16(image + CURRENT_PLAYER) <= (int16_t)be16(image + NUM_PLAYERS); \
         set_word(image, CURRENT_PLAYER, (uint16_t)(be16(image + CURRENT_PLAYER) + 1)))

/* the tide's announcement: a new tide applied (rising when its water stands higher), the same one shown as the banner
 * between it and its neighbour */
static void announce_tide(uint8_t *image, int16_t tide)
{
    int16_t now = (int16_t)be16(image + TIDE);
    if (tide != now) {
        int16_t rising = (int16_t)be16(image + (TIDE_WATER_LEVEL + (uint32_t)((int32_t)tide * 2)))
                         > (int16_t)be16(image + (TIDE_WATER_LEVEL + (uint32_t)((int32_t)now * 2)));
        set_word(image, TIDE, (uint16_t)tide);
        fmp_regs.d6 = (uint32_t)rising;          /* moveq #1 / #0,d6: play_turn's d6, which the take-off reads */
        apply_tide(image, rising);
        return;
    }
    switch (now) {
    case TIDE_NORMAL:
        draw_tide_banner(image, 0, be32(image + MAP_LOW_PTR));
        draw_tide_banner(image, 1, be32(image + MAP_NORMAL_PTR));
        break;
    case TIDE_LOW:
        draw_tide_banner(image, 1, be32(image + MAP_NORMAL_PTR));
        draw_tide_banner(image, 0, be32(image + MAP_LOW_PTR));
        break;
    case TIDE_HIGH:
        draw_tide_banner(image, 0, be32(image + MAP_NORMAL_PTR));
        draw_tide_banner(image, 1, be32(image + MAP_HIGH_PTR));
        break;
    }
}

/* $105E2: a round, turns 3-25: the state packed (what a save writes), the astronefs' owners recorded, the round's
 * banner, the tide. Then for every player the penalty (check_mountain_tanks applying it) and its turrets counted; the
 * player bits and the tide's hex flags; every player's stuck flags; the penalty again. Then each active player's turn:
 * its view and timer (begin_player_turn), the tide's flags, a mountain-tank breach's PENALTY message and five points
 * off `base_points` (not below 0), human_turn or computer_turn, a save the turn asked for (the disks swapped around
 * it), the shots back, the penalty, the player's view saved. CURRENT_PLAYER ends on the last player.
 * Register map: d4 base_points, d5 the scheduled tide -- human_turn hands both to human_turn_loop. */
static void play_round(uint8_t *image, int16_t base_points);

void play_turn(uint8_t *image, int16_t base_points)
{
    KEEPING_REG(fmp_regs.d6, play_round(image, base_points));   /* the original's movem; d6 the tide's rise (regs.h) */
}

static void play_round(uint8_t *image, int16_t base_points)
{
    pack_game_state(image);
    record_astronef_owners(image);
    show_round_banner(image);
    int16_t tide = image[TIDE_SCHEDULE + (uint32_t)(int32_t)(int16_t)be16(image + TURN_NUMBER)];
    announce_tide(image, tide);
    set_mouse_hidden(image, 0);
    FOR_EACH_PLAYER(image) {
        int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
        check_mountain_tanks(image, player, 1);
        int16_t left = count_turrets_left(image, player);
        set_word(image, TURRETS_LEFT + (uint32_t)((int32_t)(int16_t)be16(image + CURRENT_PLAYER) * 2), (uint16_t)left);
    }
    init_player_bits(image);
    apply_tide_to_board(image);
    FOR_EACH_PLAYER(image)
        update_unit_stuck_flags(image, (int16_t)be16(image + CURRENT_PLAYER));
    FOR_EACH_PLAYER(image)
        check_mountain_tanks(image, (int16_t)be16(image + CURRENT_PLAYER), 1);
    FOR_EACH_PLAYER(image) {
        uint32_t slot = 2u * (uint32_t)(int32_t)(int16_t)be16(image + CURRENT_PLAYER);
        if (!be16(image + (PLAYER_ACTIVE + slot)))
            continue;
        select_released(image);                      /* wait_select_released, its poll counted */
        begin_player_turn(image, (int16_t)be16(image + CURRENT_PLAYER));
        apply_tide_to_board(image);
        int16_t points = base_points;
        if (check_mountain_tanks(image, (int16_t)be16(image + CURRENT_PLAYER), 0)) {
            points = (int16_t)(points - PENALTY_POINTS);
            if (points < 0)
                points = 0;
            set_mouse_hidden(image, 1);
            xbios_vsync(image);
            copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
            show_message(image, PENALTY_TEXT);
            swap_screens(image);
            wait_click_or_4s(image);
        }
        set_mouse_hidden(image, 0);
        slot = 2u * (uint32_t)(int32_t)(int16_t)be16(image + CURRENT_PLAYER);
        int16_t kind = (int16_t)be16(image + (PLAYER_KIND + slot));
        if (!kind)
            human_turn(image, points, base_points, tide);
        else
            computer_turn(image, points, kind);
        set_word(image, COMPUTER_VIEW_SHOWN, 0);
        if (be16(image + SKIP_REQUESTED)) {
            set_word(image, SKIP_REQUESTED, 0);
            prompt_save_disk(image);
            save_game_dialog(image);
            prompt_game_disk(image);
        }
        reset_shots(image);
        check_mountain_tanks(image, (int16_t)be16(image + CURRENT_PLAYER), 1);
        save_player_state(image, (int16_t)be16(image + CURRENT_PLAYER));
    }
    set_word(image, CURRENT_PLAYER, (uint16_t)(be16(image + CURRENT_PLAYER) - 1));
    set_word(image, STATUS_PANEL_SHOWN, 0);
    redraw_board(image);
}
