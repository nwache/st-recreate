/* The human player's turn (FMP batch 118+), native (batch 162): human_turn_loop $11C72, the board loop a human plays a
 * turn in, and human_turn $108DC and play_turn $105E2 above it. Verified on target by atari/splice/test_splice.py
 * (gen_batch118-122 and the turn batches). */
#include "machine.h"
#include "sched.h"
#include "fmp.h"
#include "fmp_at.h"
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
#include "ikbd.h"
#include "menu.h"
#include "playfield.h"
#include "screen.h"
#include "tos.h"
#include "turn.h"
#include "regs.h"
#include "smooth_scroll.h"

/* human_turn_loop's own busy-waits: a key's release (last_key) after the key's action, each at the instruction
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

FMP_AT(0x2aee0) int16_t click_refused;
FMP_AT(0x28ef6) const int16_t fire_mark_dy[FIRE_MARK_LAST_FRAME + 1] = {12, 8, 3};
FMP_AT(0x13806) const char time_out_text[] = "TIME OUT";

/* the loop's state. The original keeps the first block (panel .. capturer) in its frame and hands its words down by
 * address; names.txt's drag_dx / drag_active / drag_dy (-0x24 / -0x22 / -0x20) are context guesses for panel_y,
 * panel_x and scroll */
struct turn_loop {
    int16_t panel_y, panel_x;     /* the selected unit's panel corner (handle_*_click's panel refs) */
    int16_t scroll;               /* the panel's list scroll */
    int16_t row, col;             /* the hex under the pointer (screen_to_hex / unit_at_screen) */
    int16_t row2, col2;           /* the path's candidate hex, mode 0 */
    int16_t step_row, step_col;   /* a hex stepped from (hex_step) */
    int16_t redraw;               /* the view moved, draw_terrain redraws it in full (check_fire_* set it too) */
    int16_t capturer;             /* the slot count_*_combat_units names */
    int16_t x, y;                 /* the pointer on the board (mouse_x/y + the board scroll), kept across passes */
    int16_t animate;              /* the move is carried out at once (a left click), not stepped */
    int16_t move_mask;            /* the hex_flags bits that bar the selected unit's move */
    int16_t saved_x, saved_y;     /* where the pointer goes back to when a path step is refused */
    int16_t target_no, target2_no, shooter_no, shooter2_no;   /* mode 3's picks */
    int16_t target_col, target_row, target2_col, target2_row;
    int16_t mark_frame;           /* the target marks' bob, 0-2 */
};

static int16_t others_bits(void)
{
    return other_players_bits[current_player];
}
/* a move mask for a unit of `type`: its barred bits, the other players' zones, the units */
static int16_t type_move_mask(uint8_t type)
{
    return (int16_t)(unit_terrain_masks[type] | others_bits() | HEX_OCCUPIED);
}
static int16_t unit_col(const uint8_t *unit)
{
    return (int8_t)unit[UNIT_COL];
}
static int16_t unit_row(const uint8_t *unit)
{
    return (int8_t)unit[UNIT_ROW];
}

/* wait_select_released, its polls counted at poll_select_input's site. A spent cap voids the case and is not
 * looked at here: the pass's own next poll gives up too, and the loop returns there */
static void select_released(void)
{
    (void)select_released_polled();
}

/* the unit under the pointer (its hex in col / row), 0 for none */
static int16_t clicked_unit(struct turn_loop *t)
{
    return (int16_t)unit_at_screen(t->x, t->y, &t->col, &t->row, view_col);
}

static void pointer_hex(struct turn_loop *t, int16_t *col, int16_t *row)
{
    screen_to_hex(t->x, t->y, col, row, view_col);
}

/* a unit number the board click may act on: a unit, not ore or nothing */
static int is_unit(int16_t clicked)
{
    return clicked != 0 && clicked < ORE_FIRST;
}

/* the current player's unit, not stuck, neither an astronef nor a turret: one that may move */
static int free_mover(const uint8_t *unit)
{
    return unit[UNIT_OWNER] == current_player && !(unit[UNIT_FLAGS] & FLAG_STUCK) && unit[UNIT_TYPE] != ASTRONEF
           && unit[UNIT_TYPE] != TURRET;
}

/* fire mode (F9, keypad 9, panel button 4): the selection dropped, the picks cleared. The original first clears the
 * selection only for a unit that cannot fire (above a turret, or no shots), then clears it anyway. */
static void begin_fire_mode(struct turn_loop *t)
{
    end_unit_action();
    selected_unit = 0;
    set_action_mode(MODE_FIRE);
    t->target_no = 0, t->target2_no = 0, t->shooter2_no = 0;
}

/* load / unload mode (F8, keypad 8, panel button 3) */
static void begin_load_mode(void)
{
    selected_unit = 0;
    set_action_mode(MODE_MOVE);
}

/* the selected unit's panel cleared to its corner and shown; its rects kept */
static void open_unit_panel(struct turn_loop *t, int16_t unit_no, const uint8_t *unit)
{
    selected_unit = unit_no;
    t->panel_y = 0;
    t->panel_x = 0;
    t->scroll = 0;
    unit_panel_rects = show_unit_info(t->panel_x, t->panel_y, unit);
    click_refused = 0;
}

/* Backspace: the view and the pointer brought to the planned path's last hex (mode 0, a path under way) */
static void recentre_on_path(struct turn_loop *t)
{
    int16_t last = (int16_t)(pending_move_cost - 1);
    if (!selected_unit || action_mode != MODE_PATH || pending_move_cost <= 0)
        return;
    int16_t col = path_cols[last], row = path_rows[last];
    if (col > view_col + VIEW_COLS_AHEAD) {
        view_col = (int16_t)(col - VIEW_COLS_AHEAD);
        t->redraw = 1;
    }
    if (col < view_col) {
        view_col = col;
        t->redraw = 1;
    }
    /* the view's last row from its first: an even column draws VIEW_ROWS_EVEN hexes (rows 0-9), an odd one one more */
    int16_t last_row = (col & 1) ? VIEW_ROWS_EVEN : VIEW_ROWS_EVEN - 1;
    if (row > view_row + last_row) {
        view_row = (int16_t)(row - last_row);
        t->redraw = 1;
    }
    if (row < view_row) {
        view_row = row;
        t->redraw = 1;
    }
    mouse_x = (int16_t)(hex_screen_x(col, row) + HEX_CENTRE - board_scroll_x);
    mouse_y = (int16_t)(hex_screen_y(col) + HEX_CENTRE - board_scroll_y);
}

enum next { NEXT_CLICK, NEXT_DRAW, NEXT_PANEL_ROWS, NEXT_UNIT_PANEL, NEXT_TRANSPORTER, NEXT_VOID };

/* the pass's key (last_key): what it does, and where the pass goes on (the board click, or straight to the drawing) */
static enum next turn_key(struct turn_loop *t, uint8_t key)
{
    uint32_t site = 0;
    switch (key) {
    case SCANCODE_ESC:
        end_unit_action();
        selected_unit = 0;
        pending_move_cost = 0;
        set_action_mode(action_mode);
        break;
    case SCANCODE_1: case SCANCODE_1 + 1: case SCANCODE_1 + 2: case SCANCODE_1 + 3: case SCANCODE_1 + 4: case SCANCODE_1 + 5:
        move_mouse_one_hex((int16_t)(key - SCANCODE_1));
        site = STEP_KEY_UP_PC;
        break;
    case SCANCODE_BACKSPACE:
        recentre_on_path(t);
        break;
    case SCANCODE_Q:                             /* both ways: Q scrolls down and then up */
        list_force_scroll_down = 1;
        /* falls through */
    case SCANCODE_W:
        list_force_scroll_up = 1;
        if (selected_unit && action_mode == MODE_INFORMATION)
            return NEXT_UNIT_PANEL;
        if (selected_unit && action_mode == MODE_MOVE)
            return NEXT_TRANSPORTER;
        break;
    case SCANCODE_E:
        deselect_unit(MODE_MOUNTAIN);
        break;
    case SCANCODE_S:
        save_game_dialog();
        break;
    case SCANCODE_D:
        propose_alliance();
        break;
    case SCANCODE_J:
        if ((uint16_t)ask_robot_takeover()) {
            t->redraw = 1;
            return NEXT_DRAW;
        }
        break;
    case SCANCODE_TIDE:
        tide_forecast_screen();
        break;
    case SCANCODE_LSHIFT: case SCANCODE_RSHIFT:
        t->x = (int16_t)(mouse_x + board_scroll_x);
        t->y = (int16_t)(mouse_y + board_scroll_y);
        pointer_hex(t, &t->col, &t->row);
        show_hex_terrain(t->col, t->row);
        site = TERRAIN_KEY_UP_PC;
        break;
    case SCANCODE_SPACE:
        if (turn_number == LAST_TURN) {
            deselect_unit(MODE_TAKE_OFF);
            selected_unit = 0;
            select_released();
        }
        break;
    case SCANCODE_F1: case SCANCODE_KEYPAD_1:
        deselect_unit(MODE_REBUILD);
        break;
    case SCANCODE_F3: case SCANCODE_KEYPAD_3:
        deselect_unit(MODE_FREE_STUCK);
        site = FREE_KEY_UP_PC;
        break;
    case SCANCODE_F4: case SCANCODE_KEYPAD_4:
        deselect_unit(MODE_CAPTURE);
        site = CAPTURE_KEY_UP_PC;
        break;
    case SCANCODE_F5: case SCANCODE_KEYPAD_5:
        deselect_unit(MODE_INFORMATION);
        site = INFO_KEY_UP_PC;
        break;
    case SCANCODE_F7: case SCANCODE_KEYPAD_7:
        deselect_unit(MODE_PATH);
        site = PATH_KEY_UP_PC;
        break;
    case SCANCODE_F8: case SCANCODE_KEYPAD_8:
        if (action_mode != MODE_MOVE)
            begin_load_mode();
        site = LOAD_KEY_UP_PC;
        break;
    case SCANCODE_F9: case SCANCODE_KEYPAD_9:
        if (fire_active)
            break;
        begin_fire_mode(t);
        site = FIRE_KEY_UP_PC;
        break;
    case SCANCODE_KEYPAD_PLUS:
        if (status_panel_shown)
            return NEXT_PANEL_ROWS;
        break;
    }
    if (site && !key_released_polled(site))
        return NEXT_VOID;
    return NEXT_CLICK;
}

/* ---- the board click (poll_select_input answering 2), mode by mode ---- */

/* mode 0, the path's end: the selected unit moved along it (a barge by ai_move_barge), its cost paid */
static void carry_out_path(struct turn_loop *t)
{
    uint8_t *unit = unit_record_at(selected_unit);
    if (unit[UNIT_TYPE] == BARGE)
        ai_move_barge(unit, selected_unit, pending_move_cost, t->animate, path_cols, path_rows);
    else
        ai_move_unit_along(unit, selected_unit, pending_move_cost, t->animate, path_cols, path_rows);
    t->animate = 0;
    action_points = (int16_t)(action_points - pending_move_cost);
    selected_unit = 0;
    apply_tide_to_board();
    pending_move_cost = 0;
    select_released();
}

/* mode 0: the first click picks a unit that may move (a crab carrying a super tank takes the super tank's mask) and
 * starts the path at its hex; with one picked, the path is carried out */
static void click_path(struct turn_loop *t)
{
    if (selected_unit) {
        carry_out_path(t);
        return;
    }
    int16_t clicked = clicked_unit(t);
    if (is_unit(clicked)) {
        click_refused = 1;
        const uint8_t *unit = unit_record_at(clicked);
        if (free_mover(unit)) {
            selected_unit = clicked;
            click_refused = 0;
            t->move_mask = type_move_mask(unit[UNIT_TYPE]);
            if (unit[UNIT_TYPE] == CRAB && (unit_record_at(unit[UNIT_CARGO])[UNIT_TYPE] == SUPER_TANK
                                            || unit_record_at(unit[UNIT_CARGO + 1])[UNIT_TYPE] == SUPER_TANK))
                t->move_mask = type_move_mask(SUPER_TANK);   /* a crab carrying a super tank moves as one */
        }
    }
    t->saved_x = t->x, t->saved_y = t->y;
    pending_move_cost = 0;
    path_cols[0] = (uint8_t)t->col;
    path_rows[0] = (uint8_t)t->row;
    select_released();
}

/* mode 1 with a unit picked: its panel takes the click */
static void unit_panel_click(struct turn_loop *t)
{
    selected_unit = handle_unit_panel_click(selected_unit, &t->panel_x, &t->panel_y, &t->scroll, t->x, t->y);
}

/* mode 1: a unit's information panel (not a destroyed turret's) */
static void click_information(struct turn_loop *t)
{
    if (selected_unit)
        unit_panel_click(t);
    else {
        int16_t clicked = clicked_unit(t);
        if (is_unit(clicked)) {
            click_refused = 1;
            const uint8_t *unit = unit_record_at(clicked);
            status_panel_shown = 1;
            if (!(unit[UNIT_TYPE] == TURRET && (unit[UNIT_FLAGS] & FLAG_DESTROYED)))
                open_unit_panel(t, clicked, unit);
        }
    }
    select_released();
}

/* mode 2 with a transporter picked: its panel takes the click, by type (`locked`: the left button's variant) */
static void transporter_click(struct turn_loop *t, int16_t locked)
{
    switch (unit_record_at(selected_unit)[UNIT_TYPE]) {
    case CRAB:
        if (!locked)
            handle_crab_click(&selected_unit, &carried_item, &t->panel_x, &t->panel_y, t->x, t->y);
        break;
    case LAYER:
        if (!locked)
            handle_layer_click(&selected_unit, &carried_item, &t->panel_x, &t->panel_y, t->x, t->y);
        break;
    case BARGE:
        handle_barge_click(&selected_unit, &carried_item, &t->panel_x, &t->panel_y, t->x, t->y, locked);
        break;
    case ASTRONEF:
        handle_astronef_click(&selected_unit, &carried_item, &t->scroll, &t->panel_x, &t->panel_y, t->x, t->y, locked);
        break;
    }
}

/* mode 2: a transporter of the player's, not stuck, picked (a turret stands for its astronef) and its panel opened */
static void click_load(struct turn_loop *t)
{
    if (selected_unit) {
        transporter_click(t, 0);
        select_released();
        return;
    }
    int16_t clicked = clicked_unit(t);
    if (!is_unit(clicked))
        return;
    click_refused = 1;
    const uint8_t *unit = unit_record_at(clicked);
    uint8_t type = unit[UNIT_TYPE];
    if (unit[UNIT_OWNER] == current_player && !(unit[UNIT_FLAGS] & FLAG_STUCK)
        && (type == CRAB || type == LAYER || type == BARGE || type == ASTRONEF || type == TURRET)) {
        status_panel_shown = 1;
        if (type == TURRET) {
            clicked = player_astronef[unit[UNIT_SLOT]];
            unit = unit_record_at(clicked);
        }
        open_unit_panel(t, clicked, unit);
    }
    select_released();
}

/* mode 3's target under the pointer: the unit there, or the pontoon's item when the hex carries one and the unit is
 * none, ore, or not the player's */
static int16_t fire_target(struct turn_loop *t)
{
    int16_t clicked = clicked_unit(t);
    uint8_t pontoon = pontoon_map[board_index(t->col, t->row)];
    if (pontoon && (clicked >= ORE_FIRST || clicked == 0 || unit_record_at(clicked)[UNIT_OWNER] != current_player))
        clicked = pontoon;
    return clicked;
}

/* mode 3: a ready shooter, then the target (the shooter turns to it), then a second target or the second shooter;
 * with both shooters, check_fire_pair / check_fire_single and the shot */
static void click_fire(struct turn_loop *t)
{
    if (fire_active)
        return;
    pointer_hex(t, &t->col, &t->row);
    if (!selected_unit) {
        click_refused = 1;
        selected_unit = ready_shooter(clicked_unit(t), 1);
        if (selected_unit) {
            set_mouse_cursor_shape(CURSOR_SHAPE_CUSTOM, mode_cursor_shapes[SHOOTER_CURSOR_MODE]);
            t->shooter_no = selected_unit;
            click_refused = 0;
        }
    } else if (!t->target_no) {
        click_refused = 1;
        int16_t clicked = fire_target(t), col = t->col, row = t->row;
        if ((uint16_t)can_fire_at(clicked, selected_unit, col, row, 1)) {
            t->target_no = clicked, t->target_col = col, t->target_row = row;
            set_mouse_cursor_shape(CURSOR_SHAPE_CUSTOM, mode_cursor_shapes[TARGET_CURSOR_MODE]);
            uint8_t *unit = unit_record_at(selected_unit);
            unit[UNIT_FACING] = (uint8_t)ring_direction(unit_col(unit), unit_row(unit), t->target_col, t->target_row);
            click_refused = 0;
            sfx_07();
        }
    } else {
        if (!t->target2_no && !t->shooter2_no) {
            int16_t clicked = fire_target(t), col = t->col, row = t->row;
            if ((col != t->target_col || row != t->target_row) && (uint16_t)can_fire_at(clicked, selected_unit, col, row, 2))
                t->target2_no = clicked, t->target2_col = col, t->target2_row = row;
        }
        if (!t->shooter2_no) {
            int16_t clicked = clicked_unit(t);
            if (clicked != t->shooter_no)
                t->shooter2_no = ready_shooter(clicked, t->target2_no ? 2 : 1);
        } else {
            int16_t ok = t->target2_no
                ? check_fire_pair(t->target_no, t->target2_no, t->shooter_no, t->shooter2_no, t->x, t->y, t->target_col,
                                  t->target_row, t->target2_col, t->target2_row, &t->redraw)
                : check_fire_single(t->target_no, t->shooter_no, t->shooter2_no, t->x, t->y, t->target_col,
                                    t->target_row, &t->redraw);
            if (ok) {
                fire_at_target(t->target_no, t->shooter_no, t->shooter2_no, t->target_col, t->target_row);
                set_action_mode(MODE_PATH);
                selected_unit = 0;
            }
        }
    }
    select_released();
}

/* mode 4, 1 point: the player's free combat unit next to an enemy astronef with no turret left captures it; an enemy
 * unit (not a turret or astronef) outside the other players' zones (both hexes of a barge) changes owner when two of
 * the player's combat units stand next to it */
static void click_capture(struct turn_loop *t)
{
    int16_t clicked = clicked_unit(t);
    selected_unit = 0;
    if (!is_unit(clicked))
        return;
    click_refused = 1;
    if (action_points < CAPTURE_COST)
        return;
    uint8_t *unit = unit_record_at(clicked);
    uint8_t type = unit[UNIT_TYPE];
    int16_t me = current_player, col = t->col, row = t->row;
    if (unit[UNIT_OWNER] == me) {
        if (unit[UNIT_FLAGS] & FLAG_STUCK || type > TURRET)
            return;
        int16_t astronef_no = find_capturable_astronef(col, row);
        if (!astronef_no)
            return;
        const uint8_t *astronef = unit_record_at(astronef_no);
        if (astronef[UNIT_OWNER] != me) {
            click_refused = 0;
            capture_astronef(unit, me, astronef[UNIT_SLOT]);
        }
        return;
    }
    if (type != TURRET && type != ASTRONEF) {
        int16_t others = others_bits();
        if (type == BARGE) {
            int16_t col2 = (int8_t)unit[UNIT_COL2], row2 = (int8_t)unit[UNIT_ROW2];
            if ((uint16_t)hex_flags_clear(unit_col(unit), unit_row(unit), others) && (uint16_t)hex_flags_clear(col2, row2, others)
                && count_combat_units_next_to_pair(me, unit_col(unit), unit_row(unit), col2, row2, &t->capturer) >= 2)
                selected_unit = 1;
        } else if ((uint16_t)hex_flags_clear(col, row, others) && count_adjacent_combat_units(me, col, row, &t->capturer) >= 2)
            selected_unit = 1;
    }
    if (!selected_unit)
        return;
    sfx_02();
    change_unit_owner(unit, me, t->capturer);
    action_points = (int16_t)(action_points - CAPTURE_COST);
    set_action_mode(MODE_PATH);
    selected_unit = 0;
    click_refused = 0;
    select_released();
}

/* mode 5, 2 points: one of the player's rebuildable turrets outside the other players' zones is free again and
 * counts again in its astronef's turrets */
static void click_rebuild(struct turn_loop *t)
{
    int16_t clicked = clicked_unit(t);
    if (!is_unit(clicked))
        return;
    click_refused = 1;
    if (action_points < REBUILD_COST)
        return;
    uint8_t *unit = unit_record_at(clicked);
    if (unit[UNIT_OWNER] == current_player && unit[UNIT_TYPE] == TURRET && (unit[UNIT_FLAGS] & FLAG_REBUILDABLE)
        && (uint16_t)hex_flags_clear(unit_col(unit), unit_row(unit), others_bits())) {
        unit[UNIT_FLAGS] = FLAG_FREE;
        turrets_left[unit[UNIT_SLOT]] = (int16_t)(turrets_left[unit[UNIT_SLOT]] + 1);
        action_points = (int16_t)(action_points - REBUILD_COST);
        click_refused = 0;
    }
}

/* modes 6 and 7, 1 point: the selected unit stepped onto the hex under the pointer, and the turn goes on in mode 0 */
static void step_selected_unit(struct turn_loop *t)
{
    uint8_t *unit = unit_record_at(selected_unit);
    int16_t col = t->col, row = t->row;
    unit_map[board_index(unit_col(unit), unit_row(unit))] = 0;
    unit_map[board_index(col, row)] = (uint8_t)selected_unit;
    unit[UNIT_COL] = (uint8_t)col;
    unit[UNIT_ROW] = (uint8_t)row;
    selected_unit = 0;
    apply_tide_to_board();
    action_points = (int16_t)(action_points - STEP_COST);
    set_action_mode(MODE_PATH);
    update_unit_stuck_flags(current_player);
    click_refused = 0;
    select_released();
}

/* the selected unit's neighbour under the pointer, clear of the move mask */
static int pointer_step_open(struct turn_loop *t)
{
    const uint8_t *unit = unit_record_at(selected_unit);
    return (uint16_t)hexes_adjacent(t->col, t->row, unit_col(unit), unit_row(unit)) && (uint16_t)hex_flags_clear(t->col, t->row, t->move_mask);
}

/* mode 6: the selected unit steps onto an adjacent mountain or reef hex (terrain class 3 or 4 of the normal map) that
 * only the other players' zones may block, whatever its own terrain mask */
static void click_mountain(struct turn_loop *t)
{
    if (!selected_unit) {
        if (action_points < STEP_COST)
            return;
        int16_t clicked = clicked_unit(t);
        if (!is_unit(clicked))
            return;
        click_refused = 1;
        if (free_mover(unit_record_at(clicked))) {
            selected_unit = clicked;
            t->move_mask = (int16_t)(others_bits() | HEX_OCCUPIED);
            click_refused = 0;
        }
        return;
    }
    click_refused = 1;
    pointer_hex(t, &t->col, &t->row);
    if (!pointer_step_open(t))
        return;
    int16_t class = (int16_t)terrain_class(map_normal[board_index(t->col, t->row)]);
    if (class == TERRAIN_REEF || class == TERRAIN_MOUNTAIN)
        step_selected_unit(t);
}

/* mode 7: a stuck unit whose hex suits its terrain but lies in another player's zone, with a free neighbouring hex,
 * picked; then it steps to the neighbour under the pointer */
static void click_free_stuck(struct turn_loop *t)
{
    if (selected_unit) {
        pointer_hex(t, &t->col, &t->row);
        t->move_mask = type_move_mask(unit_record_at(selected_unit)[UNIT_TYPE]);
        if (pointer_step_open(t)) {
            step_selected_unit(t);
            return;
        }
        select_released();
        return;
    }
    int16_t clicked = clicked_unit(t);
    if (is_unit(clicked)) {
        click_refused = 1;
        if (action_points < STEP_COST)
            return;
        const uint8_t *unit = unit_record_at(clicked);
        uint8_t type = unit[UNIT_TYPE];
        int16_t col = unit_col(unit), row = unit_row(unit);
        if (unit[UNIT_OWNER] == current_player && type != ASTRONEF && type != TURRET && (unit[UNIT_FLAGS] & FLAG_STUCK)
            && (uint16_t)hex_flags_clear(col, row, (int16_t)unit_terrain_masks[type]) && !(uint16_t)hex_flags_clear(col, row, others_bits())) {
            t->move_mask = type_move_mask(type);
            for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
                t->step_col = unit_col(unit);
                t->step_row = unit_row(unit);
                if (!(uint16_t)hex_step_on_board(t->step_col, t->step_row, dir))
                    continue;
                hex_step(&t->step_col, &t->step_row, dir);
                if ((uint16_t)hex_flags_clear(t->step_col, t->step_row, t->move_mask)) {
                    selected_unit = clicked;
                    click_refused = 0;
                    break;
                }
            }
        }
    }
    select_released();
}

/* mode 8: one of the player's astronefs takes off, for 4 - its turrets left points; short of them, two beeps and a
 * wait for any input. 0 when a wait's cap ran out */
static int click_take_off(struct turn_loop *t)
{
    click_refused = 1;
    int16_t clicked = clicked_unit(t);
    if (clicked < ASTRONEF_FIRST || clicked > ASTRONEF_LAST)
        return 1;
    uint8_t *unit = unit_record_at(clicked);
    if (unit[UNIT_OWNER] != current_player)
        return 1;
    int16_t cost = (int16_t)(TAKE_OFF_BASE_COST - count_turrets_left(unit[UNIT_SLOT]));
    if (action_points >= cost) {
        astronef_take_off(unit);
        action_points = (int16_t)(action_points - cost);
        click_refused = 0;
        return 1;
    }
    sfx_12_short_b();
    if (!sample_waited_out(TAKE_OFF_BEEP_WAIT_PC))
        return 0;
    sfx_12_short();
    if (!sample_waited_out(TAKE_OFF_BEEP2_WAIT_PC) || !input_released_polled())
        return 0;
    uint16_t buttons, key;                       /* each byte the high one of the word read (tst.b) */
    do {
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), TAKE_OFF_BUTTONS_PC, &buttons))
            return 0;
        if (buttons >> 8)
            break;
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&last_key), TAKE_OFF_KEY_PC, &key))
            return 0;
    } while (!(key >> 8));
    return 1;
}

/* panel button 1 or keypad +: one more row of panel buttons responds (four rows on the last turn), wrapping to none;
 * then every button and key released. 0 when the kit's cap ran out */
static int cycle_panel_rows(void)
{
    int16_t rows = (int16_t)(panel_buttons_enabled + 1);
    if (turn_number == LAST_TURN)
        rows = (int16_t)(rows % (PANEL_ROWS_LAST_TURN + 1));
    else
        rows &= PANEL_ROWS_MASK;
    panel_buttons_enabled = rows;
    return input_released_polled();
}

/* a right click: the status panel's buttons first (the always-live ones, then a row at a time as many rows as
 * respond), else the board, by mode */
static enum next board_click(struct turn_loop *t)
{
    int16_t button = find_rect_at(t->x, t->y, &panel_buttons[0][0]);
    if (button >= 0 && status_panel_shown) {
        switch (button) {
        case PANEL_BUTTON_DRAG:
            drag_status_panel(&panel_x, &panel_y, t->x, t->y, t->panel_x, t->panel_y, selected_unit, t->scroll, 0);
            return NEXT_DRAW;
        case PANEL_BUTTON_ROWS:
            return NEXT_PANEL_ROWS;
        case PANEL_BUTTON_LOOK:
            select_released();
            if (look_at_board())
                timer_event = 1;
            t->redraw = 1;
            return NEXT_DRAW;
        }
        if (panel_buttons_enabled >= 1) {
            switch (button) {
            case PANEL_BUTTON_PATH:
                deselect_unit(MODE_PATH);
                return NEXT_DRAW;
            case PANEL_BUTTON_LOAD:
                begin_load_mode();
                return NEXT_DRAW;
            case PANEL_BUTTON_FIRE:
                if (fire_active)
                    break;
                begin_fire_mode(t);
                select_released();
                return NEXT_DRAW;
            }
        }
        if (panel_buttons_enabled >= 2) {
            switch (button) {
            case PANEL_BUTTON_CAPTURE:
                deselect_unit(MODE_CAPTURE);
                select_released();
                return NEXT_DRAW;
            case PANEL_BUTTON_INFORMATION:
                deselect_unit(MODE_INFORMATION);
                select_released();
                return NEXT_DRAW;
            case PANEL_BUTTON_OVERVIEW:
                set_mouse_hidden(0);
                CALL_WITH_REG_WORD(fmp_regs.d4, t->x, overview_screen());   /* the original's x is in d4 */
                t->redraw = 1;
                select_released();
                return NEXT_DRAW;
            }
        }
        if (panel_buttons_enabled >= 3) {
            switch (button) {
            case PANEL_BUTTON_REBUILD:
                deselect_unit(MODE_REBUILD);
                return NEXT_DRAW;
            case PANEL_BUTTON_GRID:
                hex_overlay_on ^= 1;             /* the original's eori.b #1 on the word's low byte */
                t->redraw = 1;
                select_released();
                return NEXT_DRAW;
            case PANEL_BUTTON_FREE_STUCK:
                deselect_unit(MODE_FREE_STUCK);
                return key_released_polled(FREE_BUTTON_KEY_UP_PC) ? NEXT_DRAW : NEXT_VOID;
            }
        }
        if (panel_buttons_enabled == PANEL_ROWS_LAST_TURN && button == PANEL_BUTTON_TAKE_OFF) {
            deselect_unit(MODE_TAKE_OFF);
            selected_unit = 0;
            select_released();
            return NEXT_DRAW;
        }
    }
    switch (action_mode) {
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
    for (;;) {
        scroll_cols = 0;
        scroll_rows = 0;
        if (click_refused && !sample_playing) {
            click_refused = 0;
            sfx_3_plus(0);
            select_released();
        }
        uint16_t polled;
        if (!select_poll(&polled))
            return 0;
        if (polled != SELECT_LEFT)
            return 1;
        if (action_mode == MODE_PATH && selected_unit) {
            t->animate = 1;
            carry_out_path(t);
            continue;
        }
        if (action_mode == MODE_MOVE && selected_unit) {
            uint8_t type = unit_record_at(selected_unit)[UNIT_TYPE];
            if (type == BARGE || type == ASTRONEF) {
                transporter_click(t, 1);
                select_released();
            }
        }
        return 1;
    }
}

/* a refused path step: the pointer back where it was, the scroll undone */
static void snap_back(struct turn_loop *t)
{
    mouse_x = (int16_t)(t->saved_x - board_scroll_x);
    mouse_y = (int16_t)(t->saved_y - board_scroll_y);
    view_row = (int16_t)(view_row - scroll_rows);
    view_col = (int16_t)(view_col - scroll_cols);
    if (scroll_rows || scroll_cols)
        t->redraw = 1;
}

/* mode 0 with a unit picked: the hex under the pointer extends the path by one (a hex further away is reached one
 * step in its direction); back onto the last hex removes it. A blocked hex (the move mask; the path's start excepted)
 * or a path longer than the action points snaps the pointer back. */
static void drag_path(struct turn_loop *t)
{
    int16_t stepped = 0;
    pointer_hex(t, &t->col2, &t->row2);
    if (t->col2 == t->col && t->row2 == t->row)
        return;
    if (!(uint16_t)hexes_adjacent(t->col2, t->row2, t->col, t->row)) {
        t->step_col = t->col;
        t->step_row = t->row;
        int16_t dir = (int16_t)vector_octant((int16_t)(t->row2 - t->step_row), (int16_t)(t->col2 - t->step_col));
        hex_step(&t->step_col, &t->step_row, dir);
        t->col2 = t->step_col;
        t->row2 = t->step_row;
        stepped = 1;
    }
    int16_t col = t->col2, row = t->row2, steps = pending_move_cost;
    if (!(uint16_t)hex_flags_clear(col, row, t->move_mask) && !(path_cols[0] == col && path_rows[0] == row)) {
        snap_back(t);
        return;
    }
    if (steps > 0 && path_cols[steps - 1] == col && path_rows[steps - 1] == row)
        steps--;
    else if (steps < action_points) {
        steps++;
        path_cols[steps] = (uint8_t)col;
        path_rows[steps] = (uint8_t)row;
    }
    pending_move_cost = steps;
    if (steps > action_points) {
        snap_back(t);
        return;
    }
    t->col = col;
    t->row = row;
    if (!stepped) {
        t->saved_x = t->x, t->saved_y = t->y;
        return;
    }
    int16_t view_cols = (int16_t)(col - view_col);
    t->saved_x = (int16_t)(((row - view_row) << HEX_ROW_SHIFT) + HEX_HALF_WIDTH);
    if (view_cols & 1)
        t->saved_x = (int16_t)(t->saved_x - HEX_HALF_WIDTH);
    t->saved_y = (int16_t)(view_cols * HEX_COL_PIXELS + PATH_POINTER_DY);
}

/* the target mark at (col, row), bobbing through its three frames */
static void draw_fire_mark(struct turn_loop *t, int16_t col, int16_t row)
{
    int16_t y = (int16_t)(hex_screen_y(col) + fire_mark_dy[t->mark_frame]);
    int16_t x = hex_screen_x(col, row);
    draw_sprite(t->mark_frame, x, y, screen_back, fire_mark_sprites);
}

/* a shot under way (fire_active): the victim drawn for its first frames, the flash over it (the record-0 scratch
 * cleared at frame 5), and when the flash has played out the second target's shot is resolved */
static void draw_shot(struct turn_loop *t)
{
    uint8_t *back = screen_back;
    if (!fire_step)
        sfx_08();
    if (fire_step < FIRE_VICTIM_FRAMES) {
        int16_t y = hex_screen_y(fire_victim_col);
        int16_t x = hex_screen_x(fire_victim_col, fire_victim_row);
        draw_unit_icon(fire_victim, x, y, back);
    }
    if (fire_step >= 0) {
        if (fire_step == FIRE_VICTIM_FRAMES)
            crt_memset(unit_table, UNIT_RECORD_BYTES, 0);
        int16_t y = hex_screen_y(fire_col);
        int16_t x = hex_screen_x(fire_col, fire_row);
        draw_sprite(fire_step, x, y, back, flash_sprites);
    }
    fire_step = (int16_t)(fire_step + 1);
    if (fire_step < fire_timer)
        return;
    fire_active = 0;
    if (t->target2_no) {
        fire_at_target(t->target2_no, t->shooter_no, t->shooter2_no, t->target2_col, t->target2_row);
        t->target2_no = 0;
    }
}

enum pass { PASS_ON, PASS_TURN_OVER, PASS_VOID };

/* over the units, on the board: the path's step numbers (`path`), the target marks, a shot. `slide`: a smooth
 * scroll's in-between frame (the release build's), drawing only: the marks' bob and the shot left as they are (no
 * frame of it is drawn during a shot) */
static void draw_board_marks(struct turn_loop *t, int path, int slide)
{
    if (path)
        draw_path_numbers(pending_move_cost);
    if (action_mode == MODE_FIRE && t->target_no) {
        draw_fire_mark(t, t->target_col, t->target_row);
        if (t->target2_no)
            draw_fire_mark(t, t->target2_col, t->target2_row);
        if (!slide && ++t->mark_frame > FIRE_MARK_LAST_FRAME)
            t->mark_frame = 0;
    }
    if (fire_active && !slide)
        draw_shot(t);
}

/* ...and where they stand on the screen: the selected unit's panel and the item it carries, the status panel; in a
 * slide the pointer and the mode left as they are. `unseen` (the STE's glide, which hides them: include/playfield.h):
 * the pointer and the mode as ever, nothing drawn -- the usual screens draw it all when the glide ends */
static void draw_on_screen(struct turn_loop *t, int slide, int unseen)
{
    if ((action_mode == MODE_MOVE || action_mode == MODE_INFORMATION) && selected_unit) {
        if (status_panel_shown && !unseen)
            draw_selected_unit_panel(t->panel_x, t->panel_y, selected_unit, t->scroll);
        if (carried_item) {
            if (!slide)
                set_mouse_hidden(1);
            if (!unseen)
                draw_unit_icon(carried_item, (int16_t)(t->x - HEX_CENTRE - board_scroll_x),
                               (int16_t)(t->y - HEX_CENTRE - board_scroll_y), screen_back);
        } else if (!slide)
            set_mouse_hidden(0);
        if (!slide && !action_points && action_mode == MODE_MOVE) {
            set_action_mode(MODE_PATH);
            selected_unit = 0;
        }
    }
    if (status_panel_shown && !unseen)
        draw_status_panel(panel_x, panel_y, 1);
}

/* over the units, the board's marks then the screen's */
static void draw_over_units(struct turn_loop *t, int path, int slide)
{
    draw_board_marks(t, path, slide);
    draw_on_screen(t, slide, 0);
}

/* the path mode with a unit selected: its step numbers drawn */
static int path_shown(void)
{
    return selected_unit && action_mode == MODE_PATH;
}

#ifndef FMP_PINNED
/* a smooth scroll's frame: the pass's drawing over the units, drawing only */
static void slide_over_units(void *context, enum slide_layer layer)
{
    if (layer == SLIDE_OVER_UNITS)
        draw_over_units((struct turn_loop *)context, path_shown(), 1);
}
#endif

#if !defined(FMP_PINNED) && defined(FMP_STE)
struct playfield_turn { struct turn_loop *t; int path; };

/* the STE glide ended at once: the usual screens drawn with the view (their swap ends the playfield), the pass's
 * drawing only (as a slide's frame) */
static void settle_glide(struct turn_loop *t)
{
    draw_terrain(map_current, view_col, view_row, 1);
    draw_board_units(view_col, view_row);
    draw_over_units(t, path_shown(), 1);
    swap_screens();
}

/* the STE playfield's pass (include/playfield.h): the board's marks, and the screen's own state changed as the usual
 * drawing changes it (the panels themselves hidden while the board glides) */
static void playfield_layers(void *context, enum slide_layer layer)
{
    const struct playfield_turn *frame = context;
    if (layer == SLIDE_OVER_UNITS)
        draw_board_marks(frame->t, frame->path, 0);
    else if (layer == SLIDE_ON_SCREEN)
        draw_on_screen(frame->t, 0, 1);         /* hidden while the board glides: the state alone */
}
#endif

/* the pass's drawing: the board (the path and its step numbers in mode 0), the target marks, a shot, the selected
 * unit's panel and the item it carries, the status panel; then the turn's end (the timer, or a look that ended it) or
 * the screens swapped. In the release build a scroll step slides first (not during a shot, nor when the path's
 * refused step took it back); on an STE (include/playfield.h) the view glides instead, two hexes a step: a pass with
 * the display behind the view draws the next picture and returns, the edge scroll waiting while the display is more
 * than two hexes behind */
static enum pass draw_pass(struct turn_loop *t)
{
    int16_t moved = edge_scroll(t->x, t->y);
#if !defined(FMP_PINNED) && defined(FMP_STE)
    if (moved && playfield_behind()) {           /* the STE's glide still far from the view: the step waits */
        moved = 0;
        scroll_rows = scroll_cols = 0;
    }
    if (moved && !timer_event)                   /* (the turn's last pass draws as usual: no glide) */
        playfield_stride(&scroll_rows, &scroll_cols);   /* gliding: two hexes a step */
#endif
    t->redraw = (int16_t)(t->redraw + moved);
#ifndef FMP_PINNED
    int16_t from_col = view_col, from_row = view_row;
#endif
    view_row = (int16_t)(view_row + scroll_rows);
    view_col = (int16_t)(view_col + scroll_cols);
#if !defined(FMP_PINNED) && defined(FMP_STE)
    int16_t cost = pending_move_cost;           /* drag_path's change: the picture's path redrawn */
#endif
    int path = path_shown();
    if (path) {
#if !defined(FMP_PINNED) && defined(FMP_STE)
        int16_t lag_x, lag_y;                    /* the STE glide's display behind the view: the board the pointer is over */
        playfield_lag(&lag_x, &lag_y);
        t->x = (int16_t)(t->x + lag_x), t->y = (int16_t)(t->y + lag_y);
        drag_path(t);
        t->x = (int16_t)(t->x - lag_x), t->y = (int16_t)(t->y - lag_y);
#else
        drag_path(t);
#endif
    }
#if !defined(FMP_PINNED) && defined(FMP_STE)
    struct playfield_turn frame = {t, path};
    int marks_moving = fire_active || (action_mode == MODE_FIRE && t->target_no) || pending_move_cost != cost;
    if (!timer_event && playfield_pass(from_col, from_row, marks_moving, playfield_layers, &frame))
        return PASS_ON;                          /* (the usual screens' terrain left behind: panels.h's terrain_stale) */
#endif
#ifndef FMP_PINNED
    if (!fire_active)                            /* after drag_path, whose refused step takes the scroll back (snap_back) */
        smooth_scroll(from_col, from_row, view_col, view_row, slide_over_units, t);
#endif
    draw_terrain(map_current, view_col, view_row, t->redraw);
    draw_board_units(view_col, view_row);
    draw_over_units(t, path, 0);
    t->redraw = 0;
    if (!timer_event) {
        swap_screens();
        return PASS_ON;
    }
    end_unit_action();
    if (timer_event == TIMER_EVENT_EXPIRED) {
        sfx_11();
        show_message(time_out_text);
        swap_screens();
        if (!sample_waited_out(TIME_OUT_WAIT_PC))
            return PASS_VOID;
    } else
        swap_screens();
    set_action_mode(MODE_PATH);
    selected_unit = 0;
    timer_event = 0;
    return PASS_TURN_OVER;
}

/* $11C72: the human player's turn, a pass per frame until the turn timer runs out or a look at the board ends it.
 * Each pass: the turn-wide hotkeys (handle_hotkeys), the pass's key (turn_key), the right click on the status panel
 * or the board by mode (board_click), the left click (left_click), the drawing and the end test (draw_pass).
 * `x`, `y`: the pointer's board position as the original keeps it in d4 / d5 across passes; a first pass that skips
 * the click (J answered yes, keypad +) reads them as the caller left them (play_turn: its points and the tide). */
void human_turn_loop(int16_t x, int16_t y)
{
    struct turn_loop t = {.x = x, .y = y};
    status_panel_shown = 1;
    t.panel_y = 0;
    t.panel_x = 0;
    t.scroll = 0;
    carried_item = 0;
    fire_step = 0;
    fire_active = 0;
    pending_move_cost = 0;
    redraw_board();
    set_mouse_hidden(0);
    set_action_mode(MODE_PATH);
    selected_unit = 0;
    for (;;) {
        list_force_scroll_up = 0;
        list_force_scroll_down = 0;
#if !defined(FMP_PINNED) && defined(FMP_STE)
        if ((last_key || mouse_buttons) && playfield_gliding())
            settle_glide(&t);                    /* a key or a click handled on the usual screens, the board where shown */
#endif
        int16_t redraw;
        CALL_WITH_REG_WORD(fmp_regs.d4, t.x, redraw = (int16_t)handle_hotkeys());   /* the original's x is in d4 */
        t.redraw = redraw;
        enum next next = turn_key(&t, last_key);
        if (next == NEXT_CLICK) {
            t.x = (int16_t)(mouse_x + board_scroll_x);
            t.y = (int16_t)(mouse_y + board_scroll_y);
            uint16_t polled;
            if (!select_poll(&polled))
                return;
            next = polled == SELECT_RIGHT ? board_click(&t) : NEXT_DRAW;
        }
        if (next == NEXT_PANEL_ROWS)
            next = cycle_panel_rows() ? NEXT_DRAW : NEXT_VOID;
        else if (next == NEXT_UNIT_PANEL) {
            unit_panel_click(&t);
            select_released();
        } else if (next == NEXT_TRANSPORTER) {
            transporter_click(&t, 0);
            select_released();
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
void human_turn(int16_t base_points, int16_t x, int16_t y)
{
    update_unit_stuck_flags(current_player);
    start_turn_points(base_points);
    human_turn_loop(x, y);
    bank_turn_points();
}

/* play_turn's tide: the water level of each tide (a word per tide value: normal 0, low -1, high 1), the higher one
 * rising */
FMP_AT(0x296c6) const int16_t tide_water_level[TIDES] = {0, -1, 1};
FMP_AT(0x10880) const char penalty_text[] = "PENALTY";
#define PENALTY_POINTS      5                    /* a mountain-tank breach's cost to the turn's base points */

/* the players 1..num_players in current_player, as play_turn's loops step it (it is left one past the last) */
#define FOR_EACH_PLAYER() for (current_player = 1; current_player <= num_players; current_player++)

/* the tide's announcement: a new tide applied (rising when its water stands higher), the same one shown as the banner
 * between it and its neighbour */
static void announce_tide(int16_t new_tide)
{
    int16_t now = tide;
    if (new_tide != now) {
        int16_t rising = tide_water_level[new_tide] > tide_water_level[now];
        tide = new_tide;
        fmp_regs.d6 = (uint32_t)rising;          /* moveq #1 / #0,d6: play_turn's d6, which the take-off reads */
        apply_tide(rising);
        return;
    }
    switch (now) {
    case TIDE_NORMAL:
        draw_tide_banner(0, map_low);
        draw_tide_banner(1, map_normal);
        break;
    case TIDE_LOW:
        draw_tide_banner(1, map_normal);
        draw_tide_banner(0, map_low);
        break;
    case TIDE_HIGH:
        draw_tide_banner(0, map_normal);
        draw_tide_banner(1, map_high);
        break;
    }
}

/* $105E2: a round, turns 3-25: the state packed (what a save writes), the astronefs' owners recorded, the round's
 * banner, the tide. Then for every player the penalty (check_mountain_tanks applying it) and its turrets counted; the
 * player bits and the tide's hex flags; every player's stuck flags; the penalty again. Then each active player's turn:
 * its view and timer (begin_player_turn), the tide's flags, a mountain-tank breach's PENALTY message and five points
 * off `base_points` (not below 0), human_turn or computer_turn, a save the turn asked for (the disks swapped around
 * it), the shots back, the penalty, the player's view saved. current_player ends on the last player.
 * Register map: d4 base_points, d5 the scheduled tide -- human_turn hands both to human_turn_loop. */
static void play_round(int16_t base_points);

void play_turn(int16_t base_points)
{
    KEEPING_REG(fmp_regs.d6, play_round(base_points));   /* the original's movem; d6 the tide's rise (regs.h) */
}

static void play_round(int16_t base_points)
{
    pack_game_state();
    record_astronef_owners();
    show_round_banner();
    int16_t scheduled = tide_schedule[turn_number];
    announce_tide(scheduled);
    set_mouse_hidden(0);
    FOR_EACH_PLAYER() {
        check_mountain_tanks(current_player, 1);
        turrets_left[current_player] = count_turrets_left(current_player);   /* the callee leaves current_player as it is */
    }
    init_player_bits();
    apply_tide_to_board();
    FOR_EACH_PLAYER()
        update_unit_stuck_flags(current_player);
    FOR_EACH_PLAYER()
        check_mountain_tanks(current_player, 1);
    FOR_EACH_PLAYER() {
        if (!player_active[current_player])
            continue;
        select_released();                      /* wait_select_released, its poll counted */
        begin_player_turn(current_player);
        apply_tide_to_board();
        int16_t points = base_points;
        if (check_mountain_tanks(current_player, 0)) {
            points = (int16_t)(points - PENALTY_POINTS);
            if (points < 0)
                points = 0;
            set_mouse_hidden(1);
            xbios_vsync();
            copy_32000_bytes(screen_front, screen_back);
            show_message(penalty_text);
            swap_screens();
            wait_click_or_4s();
        }
        set_mouse_hidden(0);
        int16_t kind = player_is_computer[current_player];
        if (!kind)
            human_turn(points, base_points, scheduled);
        else
            computer_turn(points, kind);
        computer_view_shown = 0;
        if (skip_requested) {
            skip_requested = 0;
            prompt_save_disk();
            save_game_dialog();
            prompt_game_disk();
        }
        reset_shots();
        check_mountain_tanks(current_player, 1);
        save_player_state(current_player);
    }
    current_player = (int16_t)(current_player - 1);
    status_panel_shown = 0;
    redraw_board();
}
