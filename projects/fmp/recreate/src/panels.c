/* The panels and the board view, native (batches 151, 152): the panel drawers, then the board's terrain and units and
 * the animations over them. Verified on target by atari/splice/test_splice.py (gen_players.py and the panel, view and
 * animation batches). */
#include "machine.h"
#include "gfx.h"
#include "panels.h"
#include "text.h"
#include "misc.h"
#include "menu.h"
#include "scores.h"
#include "cargo.h"
#include "players.h"
#include "sprites.h"
#include "screen.h"
#include "cursor.h"
#include "tos.h"
#include "units.h"
#include "sched.h"
#include "board_view.h"
#include "hex.h"
#include "crt0.h"
#include "sound.h"
#include "ikbd.h"
#include "smooth_scroll.h"
#include "fmp_at.h"
#include "map_buffer.h"

/* $1599C: what a weather layer can still build -- an unowned tank, crab or pontoon left in the table */
void count_reserve_units(void)
{
    reserve_has_tank = 0;
    reserve_has_pontoon = 0;
    reserve_has_crab = 0;
    const uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (unit[UNIT_OWNER])
            continue;
        switch (unit[UNIT_TYPE]) {
        case TANK: reserve_has_tank = 1; break;
        case CRAB: reserve_has_crab = 1; break;
        case PONTOON: reserve_has_pontoon = 1; break;
        default: break;
        }
    }
}

/* one sprite of `bank` on the back screen */
static void back_sprite(int16_t index, int16_t x, int16_t y, uint8_t *bank)
{
    draw_sprite(index, x, y, screen_back, bank);
}

/* $1A2AA: a two-digit value as digit sprites: tens at x, units 8 px right (the quotient and remainder of a
 * signed division, as `divs` gives them) */
void draw_number_sprites(int16_t value, int16_t x, int16_t y)
{
    back_sprite((int16_t)(value / 10), x, y, digit_sprites);
    back_sprite((int16_t)(value % 10), (int16_t)(x + DIGIT_PIXELS), y, digit_sprites);
}

/* $15C1A: the turn's time left, three digit sprites */
void draw_timer(int16_t x, int16_t y)
{
    back_sprite(timer_minutes, x, y, digit_sprites);
    back_sprite(timer_tens, (int16_t)(x + DIGIT_PIXELS), y, digit_sprites);
    back_sprite(timer_seconds, (int16_t)(x + 2 * DIGIT_PIXELS), y, digit_sprites);
}

/* $15C86: the action points shown -- left, less the pending move's cost, plus the bonus and the spent -- as
 * two digits (the original's own sum, in words) */
void draw_action_points(int16_t x, int16_t y)
{
    draw_number_sprites((int16_t)(action_points - pending_move_cost + bonus_action_points + action_points_spent), x, y);
}

/* $15D4C: a bar `width` characters wide from cadre.pak's pieces: the left end at x, the right end at
 * x + (width - 1) * 8, then middles from x + 8 while the count, width - 3, stays >= 0 */
void draw_message_bar(int16_t x, int16_t y, int16_t width)
{
    back_sprite(BAR_LEFT, x, y, cadre_data);
    back_sprite(BAR_RIGHT, (int16_t)((int16_t)((width - 1) << 3) + x), y, cadre_data);
    width = (int16_t)(width - BAR_ENDS);
    for (x = (int16_t)(x + BAR_CHAR_PIXELS); width >= 0; width--, x = (int16_t)(x + BAR_CHAR_PIXELS))
        back_sprite(BAR_MIDDLE, x, y, cadre_data);
}

/* $15474: the panel frame at (x, y) and a swatch of the unit's slot's colour */
void draw_panel_frame(int16_t x, int16_t y, const uint8_t *unit)
{
    back_sprite(PANEL_FRAME, x, y, panel_frame_sprites);
    fill_rect((int16_t)(x + SWATCH_X0), (int16_t)(y + SWATCH_Y0), (int16_t)(x + SWATCH_X1), (int16_t)(y + SWATCH_Y1),
              player_colours[unit[UNIT_SLOT]]);
}

/* $154E4: the frame, then a shot icon per shot the unit has left (its shots byte, compared unsigned) */
void draw_combat_unit_panel(int16_t x, int16_t y, const uint8_t *unit)
{
    draw_panel_frame(x, y, unit);
    y = (int16_t)(y + SHOTS_DY);
    x = (int16_t)(x + SHOTS_DX);
    for (uint16_t shot = 0; shot < unit[UNIT_SHOTS]; shot++, x = (int16_t)(x + SHOT_STEP))
        back_sprite(PANEL_SHOT, x, y, shot_sprites);
}

/* the panel sprite of unit `unit_no`'s type: a pontoon's, else (type - 1) * 8 + 6; *type set to the type */
static int16_t panel_unit_sprite(int16_t unit_no, uint8_t *type)
{
    *type = unit_record_at(unit_no)[UNIT_TYPE];
    return *type == PONTOON ? PONTOON_SPRITE : (int16_t)((*type - 1) * UNIT_SPRITE_STRIDE + UNIT_SPRITE_BASE);
}

/* unit `unit_no` in a panel's slot at (x, y): its type's sprite, lowered by UNIT_SPRITE_DY + 1; returns the type */
static uint8_t draw_slot_unit(int16_t unit_no, int16_t x, int16_t y)
{
    uint8_t type;
    int16_t sprite = panel_unit_sprite(unit_no, &type);
    back_sprite(sprite, x, (int16_t)(unit_sprite_dy[sprite] + y + 1), unit_sprites);
    return type;
}

/* A cargo slot's item at (x, y): ore as its own sprite, a unit as its type's, nothing for an empty slot. Returns the
 * unit's type, 0 for ore or nothing. */
static uint8_t draw_cargo_item(uint8_t item, int16_t x, int16_t y)
{
    if (item >= ORE_FIRST) {
        back_sprite((int16_t)(item - ORE_FIRST), x, y, ore_sprites);
        return 0;
    }
    return item ? draw_slot_unit(item, x, y) : 0;
}

/* $15542: the frame, then the crab's two cargo slots */
void draw_crab_panel(int16_t x, int16_t y, const uint8_t *unit)
{
    draw_panel_frame(x, y, unit);
    y = (int16_t)(y + CARGO_DY);
    for (int16_t slot = 0; slot < CRAB_SLOTS; slot++, x = (int16_t)(x + CARGO_STEP))
        draw_cargo_item(unit[UNIT_CARGO + slot], x, y);
}

/* $15626: the frame, then -- only when the layer's first slot holds ore -- that ore and, in the next three
 * slots, a tank, a pontoon and a crab for what the reserve still has (count_reserve_units' flags) */
void draw_layer_panel(int16_t x, int16_t y, const uint8_t *unit)
{
    draw_panel_frame(x, y, unit);
    y = (int16_t)(y + CARGO_DY);
    uint8_t item = unit[UNIT_CARGO];
    if (item < ORE_FIRST)
        return;
    back_sprite((int16_t)(item - ORE_FIRST), x, y, ore_sprites);
    const struct { const int16_t *flag; int16_t sprite; } reserve[] = {
        {&reserve_has_tank, TANK_SPRITE}, {&reserve_has_pontoon, PONTOON_SPRITE}, {&reserve_has_crab, CRAB_SPRITE},
    };
    for (int16_t i = 0; i < (int16_t)(sizeof reserve / sizeof reserve[0]); i++)
        if (*reserve[i].flag)
            back_sprite(reserve[i].sprite, (int16_t)(x + CARGO_STEP * (i + 1)), (int16_t)(y + unit_sprite_dy[reserve[i].sprite]),
                        unit_sprites);
}

/* $15706: the frame, then the barge's four cargo slots; a crab or a layer aboard fills two of them, so the
 * next slot is skipped */
void draw_barge_panel(int16_t x, int16_t y, const uint8_t *unit)
{
    draw_panel_frame(x, y, unit);
    y = (int16_t)(y + CARGO_DY);
    for (int16_t slot = 0; slot < BARGE_SLOTS; slot++, x = (int16_t)(x + CARGO_STEP)) {
        uint8_t type = draw_cargo_item(unit[UNIT_CARGO + slot], x, y);
        if (type == CRAB || type == LAYER) {
            slot++;
            x = (int16_t)(x + CARGO_STEP);
        }
    }
}

/* the hexes a board loop walks for the view from (first_col, first_row), `columns` columns of hexes from screen row
 * `top`: as they stand, or in a smooth scroll's frame grown by a column / row toward where the view goes and shifted
 * (include/hex.h). x0 is an even column's first hex's x (an odd one's is VIEW_ODD_SHIFT left), y0 the first column's
 * y; a column walks its usual hexes plus rows_extra */
#ifndef FMP_PINNED
int16_t board_clip_bottom = VIEW_CLIP_BOTTOM;   /* include/panels.h */
uint8_t terrain_stale;
#endif

struct view_span { int16_t first_col, first_row, end_col, rows_extra, x0, y0; };

static struct view_span view_span(int16_t first_col, int16_t first_row, int16_t columns, int16_t top)
{
    int16_t cols_before = VIEW_GROW_BEFORE(VIEW_GROW_COL), rows_before = VIEW_GROW_BEFORE(VIEW_GROW_ROW);
    first_col = (int16_t)(first_col + cols_before);
    return (struct view_span){first_col, (int16_t)(first_row + rows_before),
                              (int16_t)(first_col + columns + VIEW_GROW_EXTRA(VIEW_GROW_COL)), VIEW_GROW_EXTRA(VIEW_GROW_ROW),
                              (int16_t)(rows_before * VIEW_HEX_X + VIEW_SHIFT_X), (int16_t)(top + cols_before * VIEW_HEX_Y + VIEW_SHIFT_Y)};
}

/* $15EB2: from board (col, row) on, a mark at the centre of each visible hex whose zone_overlay_map byte is
 * set: nine columns, an odd one 11 hexes across starting half a hex left, an even one 10 */
void draw_zone_overlay(int16_t col, int16_t row)
{
    struct view_span span = view_span(col, row, OVERLAY_COLUMNS, OVERLAY_TOP);
    const uint8_t *hex = zone_overlay_map + board_index(span.first_col, span.first_row);   /* muls: a long */
    int16_t y = span.y0;
    for (int16_t column = span.first_col; column < span.end_col; column++, y = (int16_t)(y + HEX_PIXELS_DOWN)) {
        int16_t across = (int16_t)(((column & 1) ? OVERLAY_ROWS_ODD : OVERLAY_ROWS_EVEN) + span.rows_extra);
        int16_t x = (int16_t)(span.x0 + ((column & 1) ? OVERLAY_ODD_X : 0));
        for (int16_t n = 0; n < across; n++, x = (int16_t)(x + HEX_PIXELS_ALONG))
            if (*hex++)
                fill_rect((int16_t)(x + ZONE_MARK_OFFSET), (int16_t)(y + ZONE_MARK_OFFSET), (int16_t)(x + ZONE_MARK_END),
                          (int16_t)(y + ZONE_MARK_END), ZONE_MARK_COLOUR);
        hex += BOARD_ROWS - across;
    }
}

/* in information mode, the unit's status bar: stuck or free */
static void draw_status_bar(int16_t x, int16_t y, const uint8_t *unit)
{
    fill_rect((int16_t)(x + ASTRONEF_BAR_X0), (int16_t)(y + ASTRONEF_BAR_Y0), (int16_t)(x + ASTRONEF_BAR_X1),
              (int16_t)(y + ASTRONEF_BAR_Y1), unit[UNIT_FLAGS] & FLAG_STUCK ? ASTRONEF_STUCK_COLOUR : ASTRONEF_FREE_COLOUR);
}

/* $15804: the frame; in information mode a status bar (stuck or free); the hold's tally -- or, when
 * ore_tally_only is set, an icon in its place and the tally the ore aboard alone -- as two digit sprites; then
 * four of the hold list's units from `first` */
void draw_astronef_panel(int16_t x, int16_t y, const uint8_t *unit, int16_t first)
{
    draw_panel_frame(x, y, unit);
    if (action_mode == MODE_INFORMATION)
        draw_status_bar(x, y, unit);
    uint8_t slot = unit[UNIT_SLOT];
    const uint8_t *list = player_unit_lists[slot];
    int16_t tally = ore_aboard[slot];
    if (ore_tally_only)
        back_sprite(PANEL_SHOT, (int16_t)(x + ASTRONEF_ICON_X), (int16_t)(y + ASTRONEF_TALLY_Y), panel_frame_sprites);
    else
        tally = (int16_t)(player_hold_counts[slot] + turrets_left[slot] + 2 * tally + 1);
    text_opaque = 0;
    set_text_colours(ASTRONEF_TALLY_INK, ASTRONEF_TALLY_PAPER);
    draw_number_sprites(tally, (int16_t)(x + ASTRONEF_TALLY_X), (int16_t)(y + ASTRONEF_TALLY_Y));
    y = (int16_t)(y + CARGO_DY);
    for (int16_t i = first; i < (int16_t)(first + ASTRONEF_HOLD_SLOTS); i++, x = (int16_t)(x + CARGO_STEP))
        if (list[i])
            draw_slot_unit(list[i], x, y);
}

/* $159FC: the panel, the current player's emblem (the last player's when it is past them), a sprite per
 * enabled button row (panel_buttons_enabled), the bar of the astronefs it holds in their slots' colours, the
 * timer (or three blank digits), the action points, the turn number and the player's name */
void draw_status_panel(int16_t x, int16_t y, int16_t show_timer)
{
    int16_t player = current_player;
    back_sprite(STATUS_FRAME, x, y, panel_frame_sprites);
    back_sprite((int16_t)((player < num_players ? player : num_players) - 1), (int16_t)(x + STATUS_EMBLEM_DX),
                (int16_t)(y + STATUS_EMBLEM_DY), emblem_sprites);
    for (int16_t line = 0; line < panel_buttons_enabled; line++)
        back_sprite((int16_t)(line + 1), x, (int16_t)(line * STATUS_LINE_STEP + y + STATUS_LINE_Y), panel_frame_sprites);
    int16_t owned = player_astronefs_owned[player];
    if (owned) {
        int16_t width = (int16_t)(STATUS_BAR_WIDTH / owned), bar_x = (int16_t)(x + STATUS_BAR_X);
        for (int16_t n = 0; n < owned; n++, bar_x = (int16_t)(bar_x + width))
            fill_rect(bar_x, (int16_t)(y + STATUS_BAR_Y0), (int16_t)(bar_x + width), (int16_t)(y + STATUS_BAR_Y1),
                      player_colours[owned_astronef_slots[player][n]]);
    }
    text_opaque = 0;
    set_text_colours(STATUS_TEXT_INK, STATUS_TEXT_PAPER);
    if (show_timer)
        draw_timer((int16_t)(x + STATUS_TIMER_DX), (int16_t)(y + STATUS_TIMER_DY));
    else
        for (int16_t digit = 0; digit < 3; digit++)
            back_sprite(0, (int16_t)(x + STATUS_TIMER_DX + digit * DIGIT_PIXELS), (int16_t)(y + STATUS_TIMER_DY), digit_sprites);
    draw_action_points((int16_t)(x + STATUS_POINTS_DX), (int16_t)(y + STATUS_POINTS_DY));
    draw_turn_number(STATUS_TURN_X, STATUS_BOTTOM_Y);
    const char *args[] = {player_names[player]};       /* gprintf's one argument, the name */
    gprintf(STATUS_NAME_X, STATUS_BOTTOM_Y, screen_back, STATUS_NAME_FORMAT, args);
}

/* $1A19C: the unit's panel by its type (a crab's, barge's, layer's, astronef's, else the combat one); in
 * information mode, for anything but an astronef, the status bar and its owner's saved action points */
void draw_selected_unit_panel(int16_t x, int16_t y, int16_t unit_no, int16_t first)
{
    const uint8_t *unit = unit_record_at(unit_no);
    switch (unit[UNIT_TYPE]) {
    case CRAB: draw_crab_panel(x, y, unit); break;
    case BARGE: draw_barge_panel(x, y, unit); break;
    case LAYER: draw_layer_panel(x, y, unit); break;
    case ASTRONEF: draw_astronef_panel(x, y, unit, first); break;
    default: draw_combat_unit_panel(x, y, unit); break;
    }
    if (action_mode != MODE_INFORMATION || unit[UNIT_TYPE] == ASTRONEF)
        return;
    draw_status_bar(x, y, unit);
    draw_number_sprites(saved_action_points[unit[UNIT_OWNER]], (int16_t)(x + ASTRONEF_TALLY_X), (int16_t)(y + ASTRONEF_TALLY_Y));
}

/* $15F6A: the six edges, clockwise from the top vertex (x, y) */
void draw_hex_outline(int16_t x, int16_t y, int16_t colour)
{
    int16_t left = (int16_t)(x - HEX_HALF_WIDTH), right = (int16_t)(x + HEX_HALF_WIDTH);
    int16_t upper = (int16_t)(y + HEX_SHOULDER), lower = (int16_t)(y + HEX_HEIGHT - HEX_SHOULDER), bottom = (int16_t)(y + HEX_HEIGHT);
    draw_line(x, y, right, upper, colour);
    draw_line(right, upper, right, lower, colour);
    draw_line(right, lower, x, bottom, colour);
    draw_line(x, bottom, left, lower, colour);
    draw_line(left, lower, left, upper, colour);
    draw_line(left, upper, x, y, colour);
}

/* per facing, the barge sprite's offset from the hex (signed bytes; facings 6 and 7 never occur, the pads are 0) */
FMP_AT(0x28f8c) const int8_t barge_icon_dx[FACINGS_PADDED] = {0, 0, 0, -16, -32, -16, 0, 0};
FMP_AT(0x28f94) const int8_t barge_icon_dy[FACINGS_PADDED] = {-24, 4, 0, 0, 4, -24, 0, 0};
/* per terrain class, its sprite in terrain_tiles */
FMP_AT(0x28f9c) const int16_t terrain_class_sprites[TERRAIN_CLASS_COUNT] = {67, 28, 75, 53, 39};
/* the status panel's buttons at the panel's corner (0, 0), find_rect_at's table; translate_rect_table copies it, moved,
 * to panel_buttons */
FMP_AT(0x2955a) const int16_t panel_buttons_template[PANEL_BUTTON_ENTRIES][RECT_ENTRY_WORDS] = {
    {0, 0, 40, 0, 43}, {1, 40, 80, 22, 43}, {2, 4, 27, 43, 67}, {3, 28, 50, 43, 67}, {4, 51, 73, 43, 67},
    {5, 4, 27, 67, 91}, {6, 28, 50, 67, 91}, {7, 51, 73, 67, 91}, {8, 4, 27, 91, 115}, {9, 28, 50, 91, 115},
    {10, 51, 73, 91, 115}, {11, 4, 72, 115, 139}, {LOOK_DONE_BUTTON, 40, 80, 0, 21}, {RECT_NONE, 0, 0, 0, 0},
};
/* [facing][towards]: the facing one turn nearer `towards` */
FMP_AT(0x29baa) const int16_t unit_turn_table[HEX_DIRECTIONS][HEX_DIRECTIONS] = {
    {0, 1, 1, 1, 5, 5}, {0, 1, 2, 2, 0, 0}, {1, 1, 2, 3, 3, 3}, {4, 2, 2, 3, 4, 4}, {5, 5, 3, 3, 4, 5}, {0, 0, 0, 4, 4, 5},
};
/* per facing, a move's slide a frame, in half pixels */
FMP_AT(0x29bf2) const int16_t unit_step_dx[HEX_DIRECTIONS] = {2, 4, 2, -2, -4, -2};
FMP_AT(0x29bfe) const int16_t unit_step_dy[HEX_DIRECTIONS] = {-3, 0, 3, 3, 0, -3};
FMP_AT(0x2acba) int16_t panel_buttons[PANEL_BUTTON_ENTRIES][RECT_ENTRY_WORDS];
FMP_AT(0x2b1aa) int16_t shot_animating;

/* the sprite of a type facing `facing`: (type - 1) * 8 + facing */
static int16_t icon_index(int16_t type, int16_t facing)
{
    return (int16_t)(facing + (int16_t)((type - 1) * ICON_FACINGS_PER_TYPE));
}

/* a unit sprite on `screen`, lowered by unit_sprite_dy[index] and `dy` more */
static void icon_unit_sprite(int16_t index, int16_t x, int16_t y, int16_t dy, uint8_t *screen)
{
    draw_sprite(index, x, (int16_t)(y + unit_sprite_dy[index] + dy), screen, unit_sprites);
}

/* $15004: unit `unit_no` (or ore, from ORE_FIRST) at (x, y) on `screen`, by type: a turret's base and gun (or its
 * wreck), a crab with up to two cargo beside it, a barge offset by its facing (the loaded sprite when it carries
 * anything), a layer with ore it carries, the pontoon, the astronef; the others by type and facing. All but the
 * pontoon and the turret then get their owner's colour dot (player_colours by UNIT_SLOT), on `screen`. */
void draw_unit_icon(int16_t unit_no, int16_t x, int16_t y, uint8_t *screen)
{
    if (unit_no >= ORE_FIRST) {
        draw_sprite((int16_t)(unit_no - ORE_FIRST), x, y, screen, ore_sprites);
        return;
    }
    int16_t dot_x = x, dot_y = y;
    const uint8_t *unit = unit_record_at(unit_no);
    int16_t type = unit[UNIT_TYPE], facing = unit[UNIT_FACING];
    switch (type) {
    case TURRET:
        draw_sprite(ICON_TURRET_BASE, x, y, screen, shot_sprites);
        if (unit[UNIT_FLAGS] & FLAG_DESTROYED)
            draw_sprite(ICON_TURRET_WRECK, x, y, screen, shot_sprites);
        else
            icon_unit_sprite((int16_t)(facing + ICON_TURRET_TOP), x, y, 0, screen);
        break;
    case CRAB: {
        icon_unit_sprite((int16_t)(facing + ICON_CRAB), x, y, 0, screen);
        int16_t spread = 0;
        if (unit[UNIT_CARGO] && unit[UNIT_CARGO + 1])
            x = (int16_t)(x - ICON_CARGO_SPREAD / 2), spread = ICON_CARGO_SPREAD;
        for (int slot = 0; slot < CRAB_SLOTS; slot++, x = (int16_t)(x + spread)) {
            uint8_t cargo = unit[UNIT_CARGO + slot];
            if (cargo >= ORE_FIRST) {
                draw_sprite((int16_t)(cargo - ORE_FIRST), x, y, screen, ore_sprites);
            } else if (cargo) {
                int16_t cargo_type = unit_record_at(cargo)[UNIT_TYPE];
                icon_unit_sprite(cargo_type == PONTOON ? ICON_PONTOON : icon_index(cargo_type, facing), x, y, ICON_CARGO_DY, screen);
            }
        }
        break;
    }
    case BARGE: {
        int loaded = 0;
        for (int slot = 0; slot < CARGO_SLOTS && !loaded; slot++)
            loaded = unit[UNIT_CARGO + slot] != 0;
        x = (int16_t)(x + barge_icon_dx[facing]);
        y = (int16_t)(y + barge_icon_dy[facing]);
        if (loaded)
            draw_sprite(facing, x, y, screen, icon_sprites);
        else
            draw_sprite((int16_t)(facing + ICON_BARGE_EMPTY), x, y, screen, unit_sprites);
        break;
    }
    case LAYER:
        icon_unit_sprite((int16_t)(facing + ICON_LAYER), x, y, 0, screen);
        if (unit[UNIT_CARGO] >= ORE_FIRST)
            draw_sprite((int16_t)(unit[UNIT_CARGO] - ORE_FIRST), x, y, screen, ore_sprites);
        break;
    case PONTOON:
        icon_unit_sprite(ICON_PONTOON, x, y, 0, screen);
        break;
    case ASTRONEF:
        if (facing & 1)
            draw_sprite(ICON_ASTRONEF_ODD, x, (int16_t)(y - ICON_ASTRONEF_NUDGE), screen, shot_sprites);
        else
            draw_sprite(ICON_ASTRONEF_EVEN, (int16_t)(x - ICON_ASTRONEF_NUDGE), y, screen, shot_sprites);
        break;
    default:
        icon_unit_sprite(icon_index(type, facing), x, y, 0, screen);
    }
    if (type == PONTOON || type == TURRET)
        return;
    uint8_t *back = screen_back;
    screen_back = screen;
    fill_rect((int16_t)(dot_x + OWNER_DOT_FROM), (int16_t)(dot_y + OWNER_DOT_FROM), (int16_t)(dot_x + OWNER_DOT_TO),
              (int16_t)(dot_y + OWNER_DOT_TO), player_colours[unit[UNIT_SLOT]]);
    screen_back = back;
}

/* $1490E: the units of the view from (first_col, first_row) on the back screen, column by column (a column is a
 * screen row of hexes), each hex its pontoon layer then what stands on it: a barge only at its own (head) hex,
 * and the astronefs held back and drawn last, over everything. The clip rows are opened to the whole screen. */
void draw_board_units(int16_t first_col, int16_t first_row)
{
    struct view_span span = view_span(first_col, first_row, VIEW_COLUMNS, VIEW_TOP_Y);
    first_row = span.first_row;
    int16_t held_unit[MAX_PLAYERS], held_x[MAX_PLAYERS], held_y[MAX_PLAYERS], held = 0, y = span.y0;
    set_clip_y(0, BOARD_CLIP_BOTTOM);
    int32_t hex = board_index(span.first_col, first_row);   /* muls: the whole product */
    for (int16_t col = span.first_col; col < span.end_col; col++, y = (int16_t)(y + VIEW_HEX_Y)) {
        int16_t rows = (int16_t)(VIEW_ROWS_EVEN + (col & 1) + span.rows_extra), x = (int16_t)(span.x0 + (col & 1 ? -VIEW_ODD_SHIFT : 0));
        for (int16_t row = 0; row < rows; row++, hex++, x = (int16_t)(x + VIEW_HEX_X)) {
            uint8_t pontoon = pontoon_map[hex], unit = unit_map[hex];
            if (pontoon)
                draw_unit_icon(pontoon, x, y, screen_back);
            if (!unit)
                continue;
            if (unit >= ASTRONEF_FIRST && unit <= ASTRONEF_LAST) {
                held_unit[held] = unit, held_x[held] = x, held_y[held] = y, held++;
                continue;
            }
            if (unit >= BARGE_FIRST && unit <= BARGE_LAST) {
                const uint8_t *barge = unit_record_at(unit);
                if ((int8_t)barge[UNIT_COL] != col || (int8_t)barge[UNIT_ROW] != (int16_t)(first_row + row))
                    continue;
            }
            draw_unit_icon(unit, x, y, screen_back);
        }
        hex += BOARD_ROWS - rows;
    }
    for (int16_t n = 0; n < held; n++)
        draw_unit_icon(held_unit[n], held_x[n], held_y[n], screen_back);
}

/* $1480A: when `to_buffer`, the view's terrain from `map` (a byte per hex) drawn into pak_screen_buffer -- the
 * same walk as draw_board_units, each hex a terrain tile and, while hex_overlay_on, the overlay tile over it; then,
 * either way, the buffer copied to the back screen */
void draw_terrain(const uint8_t *map, int16_t first_col, int16_t first_row, int16_t to_buffer)
{
#ifndef FMP_PINNED
    if (terrain_stale)
        to_buffer = 1, terrain_stale = 0;
    if (to_buffer && map_buffer_view(map, first_col, first_row, pak_screen_buffer, screen_back)) {   /* the release build's */
        set_clip_y(0, VIEW_CLIP_BOTTOM);         /* the window the loop below leaves, for what is drawn next */
        return;                                  /* both copies made */
    }
#endif
    if (to_buffer) {
        uint8_t *back = screen_back;
        screen_back = pak_screen_buffer;
        set_clip_y(0, VIEW_CLIP_BOTTOM);
        const uint8_t *hex = map + board_index(first_col, first_row);   /* muls: the whole product */
        int16_t y = VIEW_TOP_Y;
        for (int16_t col = first_col; col < (int16_t)(first_col + VIEW_COLUMNS); col++, y = (int16_t)(y + VIEW_HEX_Y)) {
            int16_t rows = (int16_t)(VIEW_ROWS_EVEN + (col & 1)), x = (int16_t)(col & 1 ? -VIEW_ODD_SHIFT : 0);
            for (int16_t row = 0; row < rows; row++, hex++, x = (int16_t)(x + VIEW_HEX_X)) {
                draw_tile32_aligned(*hex, x, y, screen_back, terrain_tiles);
                if (hex_overlay_on)
                    draw_tile16_aligned(0, x, y, screen_back, hex_overlay_bank);
            }
            hex += BOARD_ROWS - rows;
        }
        screen_back = back;
    }
    copy_32000_bytes(pak_screen_buffer, screen_back);
}

/* the view's terrain at the current tide from its corner, into the buffer (to_buffer) and to the back screen */
static void draw_view_terrain(int16_t to_buffer)
{
    draw_terrain(map_current, view_col, view_row, to_buffer);
}

/* a frame of the board from the buffer: the terrain, then the units */
static void draw_view_frame(void)
{
    int16_t col = view_col, row = view_row;
    draw_terrain(map_current, col, row, 0);
    draw_board_units(col, row);
}

/* the status panel at its place, when it is up */
static void draw_shown_status_panel(void)
{
    if (status_panel_shown)
        draw_status_panel(panel_x, panel_y, 1);
}

/* $1C1A0: the current view's terrain and units into pak_screen_buffer, the background of the move animations (and
 * by draw_terrain's tail, copied to the back screen) */
void render_view_to_buffer(void)
{
    int16_t col = view_col, row = view_row;
    draw_terrain(map_current, col, row, 1);
    uint8_t *back = screen_back;
    screen_back = pak_screen_buffer;
    draw_board_units(col, row);
    screen_back = back;
}

/* $14FB8: the view's terrain and units, the status panel when it is shown, then the screens swapped */
void redraw_board(void)
{
    int16_t col = view_col, row = view_row;
    draw_terrain(map_current, col, row, 1);
    draw_board_units(col, row);
    draw_shown_status_panel();
    swap_screens();
}

/* $20C74: a shot at screen (x, y): the shot sound, then fire_timer frames (re-read each pass) of the board redrawn
 * from the terrain buffer the first draw fills, the target (record 0) under the first frames and cleared at the
 * next, the frame's flash, the status panel when up, the screens swapped */
void animate_shot(int16_t x, int16_t y)
{
    shot_animating = 1;
    draw_view_terrain(1);
    sfx_08();
    fire_timer = FIRE_TIMER_START;
    for (int16_t frame = 0; frame < fire_timer; frame++) {
        draw_view_frame();
        if (frame < SHOT_TARGET_FRAMES)
            draw_unit_icon(0, x, y, screen_back);
        else if (frame == SHOT_TARGET_FRAMES)
            crt_memset(unit_table, 1u << UNIT_RECORD_SHIFT, 0);
        draw_sprite(frame, x, y, screen_back, flash_sprites);
        draw_shown_status_panel();
        swap_screens();
    }
    shot_animating = 0;
}

/* a press (a mouse button or a key) while a computer plays: what cuts the view's animations short */
static int skip_pressed(void)
{
    return (mouse_buttons || last_key) && player_is_computer[current_player];
}

static int16_t axis_step(int16_t from, int16_t to)
{
    return from < to ? 1 : from > to ? -1 : 0;
}

/* $18382: the view scrolled from (col, row) to (to_col, to_row) a hex a frame, each axis stepping by its sign
 * until it arrives; a press while a computer plays stops it (1). The view is left where it stopped. */
int16_t scroll_view_to(int16_t col, int16_t row, int16_t to_col, int16_t to_row)
{
    int16_t col_step = axis_step(col, to_col), row_step = axis_step(row, to_row), stopped = 0;
    while (col != to_col || row != to_row) {
        draw_terrain(map_current, col, row, 1);
        draw_board_units(col, row);
#ifndef FMP_PINNED
        int16_t from_col = col, from_row = row;
#endif
        if (col != to_col)
            col = (int16_t)(col + col_step);
        if (row != to_row)
            row = (int16_t)(row + row_step);
        swap_screens();
        if (skip_pressed()) {
            stopped = 1;
            break;
        }
#ifndef FMP_PINNED
        smooth_scroll(from_col, from_row, col, row, 0, 0);   /* the release build's in-between frames */
#endif
    }
    view_col = col;
    view_row = row;
    return stopped;
}

/* $18442: the landing marker (unit_no, orientation) moved from (x, y) along a path of pixel steps (step_xs /
 * step_ys, ended by PATH_STEP_END in step_xs), half a step a frame over the redrawn board, then the mouse put at the
 * end; when `skippable`, a press while a computer plays stops it (1) */
int32_t animate_path(int16_t x, int16_t y, int16_t unit_no, int16_t orientation, const int16_t *step_xs, const int16_t *step_ys,
                     int16_t skippable)
{
    draw_view_terrain(1);
    for (int16_t step = 0; step_xs[step] != PATH_STEP_END; step++)
        for (int16_t frame = 0; frame < PATH_FRAMES_PER_STEP; frame++) {
            draw_view_frame();
            draw_landing_marker(x, y, orientation, unit_no);
            x = (int16_t)(x + (step_xs[step] >> 1));
            y = (int16_t)(y + (step_ys[step] >> 1));
            swap_screens();
            if (skip_pressed() && skippable)
                return 1;
        }
    mouse_x = x;
    mouse_y = y;
    return 0;
}

/* show_hex_terrain's wait for the key's release (last_key, which the IKBD interrupt writes) */
#define TERRAIN_KEY_UP_WAIT_PC 0x15e94u

/* $15DCE: the terrain class of (col, row) on the current map as its sprite in a small framed window in the
 * middle of a copy of the front screen, with a hex outline beside it, until the key is released; then the
 * board redrawn and the cursor shown */
void show_hex_terrain(int16_t col, int16_t row)
{
    set_mouse_hidden(1);
    xbios_vsync();
    copy_32000_bytes(screen_front, screen_back);
    int16_t x = (SCREEN_PIXELS - TERRAIN_VIEW_WIDTH) / 2, y = (SCREEN_ROWS - TERRAIN_VIEW_HEIGHT) / 2;
    draw_message_bar(x, y, TERRAIN_VIEW_WIDTH >> CELL_SHIFT);
    int16_t class = (int16_t)terrain_class(map_current[board_index(col, row)]);
    draw_sprite(terrain_class_sprites[class], (int16_t)(x + TERRAIN_SPRITE_DX), (int16_t)(y + TERRAIN_SPRITE_DY), screen_back,
                terrain_tiles);
    draw_hex_outline((int16_t)(x + TERRAIN_OUTLINE_DX), (int16_t)(y + TERRAIN_SPRITE_DY), 0);
    swap_screens();
    if (!sched_wait8(LOW_MEMORY, ADDRESS_OF(&last_key), 0, TERRAIN_KEY_UP_WAIT_PC))
        return;
    redraw_board();
    set_mouse_hidden(0);
}

/* the status panel's buttons moved to its corner (x, y) */
static void place_panel_buttons(int16_t x, int16_t y)
{
    translate_rect_table(x, y, (uint8_t *)panel_buttons, (const uint8_t *)panel_buttons_template);
}

/* $14EAC: a free look at the board with the status panel (moved left of LOOK_PANEL_MAX_X meanwhile) until a key
 * (1 for Return), a press (1 on the panel's LOOK_DONE_BUTTON) or the turn timer running out (1); the panel then
 * put back and the board redrawn. The original redraws until one comes: a case's static input ends the first. */
int16_t look_at_board(void)
{
    int16_t saved_x = panel_x, done = 0;
    if (panel_x > LOOK_PANEL_MAX_X)
        panel_x = LOOK_PANEL_MAX_X;
    place_panel_buttons(panel_x, panel_y);
    draw_view_terrain(1);
    for (;;) {
        draw_view_frame();
        draw_status_panel(panel_x, panel_y, 0);
        swap_screens();
        if (last_key) {
            done = last_key == SCANCODE_RETURN;
            break;
        }
        uint16_t pressed;
        if (!select_poll(&pressed))
            break;                                     /* the kit's cap ran out: the case is void */
        if (pressed) {
            done = find_rect_at(mouse_x, mouse_y, panel_buttons[0]) == LOOK_DONE_BUTTON;
            break;
        }
        if (timer_event) {
            done = 1;
            break;
        }
    }
    panel_x = saved_x;
    place_panel_buttons(saved_x, panel_y);
    redraw_board();
    if (timer_event)
        done = 1;
    return done;
}

/* a dragged panel's corner (*x, *y) follows the mouse while the button stays down, `frame` drawing each step; then *x
 * snapped to PANEL_X_SNAP. 0 when the kit's cap ran out (the case is void). */
static int drag_panel(int16_t *x, int16_t *y, int16_t grab_x, int16_t grab_y, void (*frame)(const void *), const void *what)
{
    int16_t dx = (int16_t)(grab_x - board_scroll_x - *x), dy = (int16_t)(grab_y - board_scroll_y - *y);
    set_mouse_hidden(1);
    for (;;) {
        uint16_t pressed;
        if (!select_poll(&pressed))
            return 0;
        if (!pressed)
            break;
        *x = (int16_t)(mouse_x - dx);
        *y = (int16_t)(mouse_y - dy);
        frame(what);
        swap_screens();
    }
    *x = (int16_t)(*x & PANEL_X_SNAP);
    set_mouse_hidden(0);
    return 1;
}

/* what drag_unit_panel redraws under its panel: the unit, its panel's corner and its list's scroll */
struct unit_drag { int16_t unit_no; const int16_t *x, *y; int16_t scroll; };

static void unit_drag_frame(const void *what)
{
    const struct unit_drag *d = what;
    draw_view_frame();
    draw_status_panel(panel_x, panel_y, 1);
    draw_selected_unit_panel(*d->x, *d->y, d->unit_no, d->scroll);
}

/* $1AFA0: the selected unit's panel dragged by the mouse while the button stays down (grabbed at (grab_x, grab_y)
 * on the board, `*x` / `*y` the panel's corner), the board and status panel redrawn under it each frame; then
 * *x snapped to PANEL_X_SNAP and the panel's rects moved with it */
void drag_unit_panel(int16_t unit_no, int16_t *x, int16_t *y, int16_t grab_x, int16_t grab_y, int16_t scroll)
{
    struct unit_drag d = {unit_no, x, y, scroll};
    if (drag_panel(x, y, grab_x, grab_y, unit_drag_frame, &d))
        translate_rect_table(*x, *y, (uint8_t *)unit_panel_rects, (const uint8_t *)active_buttons);
}

/* what drag_status_panel redraws: the status panel's corner, the unit panel (when unit_no) and the overview flag */
struct status_drag { const int16_t *x, *y; int16_t unit_x, unit_y, unit_no, scroll, overview; };

static void status_drag_frame(const void *what)
{
    const struct status_drag *d = what;
    if (!d->overview)
        draw_view_frame();
    else
        draw_overview(0);
    if (d->unit_no && !d->overview)
        draw_selected_unit_panel(d->unit_x, d->unit_y, d->unit_no, d->scroll);
    draw_status_panel(*d->x, *d->y, 1);
}

/* $1B08E: the status panel dragged likewise (grabbed at (grab_x, grab_y), `*x` / `*y` its corner) over the board --
 * or over the overview, with `overview` -- the selected unit's panel redrawn too when `unit_no` is set (and not on
 * the overview); then *x snapped and the panel's buttons moved with it */
void drag_status_panel(int16_t *x, int16_t *y, int16_t grab_x, int16_t grab_y, int16_t unit_x, int16_t unit_y, int16_t unit_no,
                       int16_t scroll, int16_t overview)
{
    struct status_drag d = {x, y, unit_x, unit_y, unit_no, scroll, overview};
    if (drag_panel(x, y, grab_x, grab_y, status_drag_frame, &d))
        place_panel_buttons(*x, *y);
}

/* $1B184: a click at (x, y) on the selected unit's panel: buttons 5 / 6 scroll its list down / up within
 * 0..UNIT_LIST_SCROLL_MAX (forced while list_force_scroll_down / _up is set), 7 drags the panel, 8 closes it (0 back,
 * else `selected`), 9 toggles bit 0 of ore_tally_only's low byte */
int16_t handle_unit_panel_click(int16_t selected, int16_t *panel_x_at, int16_t *panel_y_at, int16_t *scroll, int16_t x, int16_t y)
{
    int16_t button = find_rect_at(x, y, unit_panel_rects);
    if (list_force_scroll_down)
        button = UNIT_BUTTON_SCROLL_DOWN;
    else if (list_force_scroll_up)
        button = UNIT_BUTTON_SCROLL_UP;
    switch (button) {
    case UNIT_BUTTON_SCROLL_DOWN:
        if (*scroll > 0)
            (*scroll)--;
        break;
    case UNIT_BUTTON_SCROLL_UP:
        if (*scroll < UNIT_LIST_SCROLL_MAX)
            (*scroll)++;
        break;
    case UNIT_BUTTON_DRAG:
        drag_unit_panel(selected, panel_x_at, panel_y_at, x, y, *scroll);
        break;
    case UNIT_BUTTON_CLOSE:
        selected = 0;
        break;
    case UNIT_BUTTON_TOGGLE:
        ore_tally_only ^= 1;                           /* the original's bchg on the word's low byte */
        break;
    }
    return selected;
}

/* the unit's icon at (x, y) over the rendered view (pak_screen_buffer), the status panel when up, the screens swapped */
static void unit_move_frame(int16_t unit_no, int16_t x, int16_t y)
{
    copy_32000_bytes(pak_screen_buffer, screen_back);
    draw_unit_icon(unit_no, x, y, screen_back);
    draw_shown_status_panel();
    swap_screens();
}

/* $1C1E4: `unit_no` animated along `steps` hexes of a path (its columns and rows as byte arrays, `steps` + 1 hexes;
 * a barge one step fewer), over the view rendered to pak_screen_buffer, with the move sound looping (5 for a barge or
 * a boat, else 6). At each step the view recentres on a hex off screen, the unit turns a facing at a time towards the
 * next hex (unit_turn_table; a frame and MOVE_TURN_VSYNCS VBLs each), then slides there in MOVE_SLIDE_FRAMES frames
 * (unit_step_dx / dy, in half pixels). Then the board is redrawn with the unit at the path's end. */
void animate_unit_move(int16_t unit_no, int16_t steps, const uint8_t *cols, const uint8_t *rows)
{
    if (!steps)
        return;
    render_view_to_buffer();
    uint8_t *unit = unit_record_at(unit_no);
    if (unit[UNIT_TYPE] == BARGE)
        steps--;
    sfx_loop(unit[UNIT_TYPE] == BARGE || unit[UNIT_TYPE] == BOAT ? MOVE_SFX_SHIP : MOVE_SFX_LAND);
    for (int16_t step = 0; step < steps; step++) {
        int16_t x = hex_screen_x(cols[step], rows[step]), y = hex_screen_y(cols[step]);
        if (x > MOVE_VIEW_X_MAX || x < MOVE_VIEW_MIN || y < MOVE_VIEW_MIN || y > MOVE_VIEW_Y_MAX) {
            center_view_on(cols[step], rows[step]);
            render_view_to_buffer();
        }
        x = hex_screen_x(cols[step], rows[step]);
        y = hex_screen_y(cols[step]);
        int16_t facing = unit[UNIT_FACING];
        if (facing > FACINGS - 1)
            facing = 0;
        int16_t next = (int16_t)(step + 1);
        int16_t towards = hex_direction_to(cols[step], rows[step], cols[next], rows[next]);
        int16_t previous;
        do {
            previous = facing;
            facing = unit_turn_table[facing][towards];
            unit[UNIT_FACING] = (uint8_t)facing;
            if (facing != previous) {
                unit_move_frame(unit_no, x, y);
                for (int16_t vbl = 0; vbl < MOVE_TURN_VSYNCS; vbl++)
                    xbios_vsync();
            }
        } while (facing != towards);
        int16_t dx = unit_step_dx[facing], dy = unit_step_dy[facing], slide_x = 0, slide_y = 0;
        for (int16_t frame = 0; frame < MOVE_SLIDE_FRAMES; frame++) {
            slide_x = (int16_t)(slide_x + dx);
            slide_y = (int16_t)(slide_y + dy);
            unit_move_frame(unit_no, (int16_t)(x + (slide_x >> 1)), (int16_t)(y + (slide_y >> 1)));
        }
    }
    draw_view_terrain(1);
    draw_board_units(view_col, view_row);
    draw_unit_icon(unit_no, hex_screen_x(cols[steps], rows[steps]), hex_screen_y(cols[steps]), screen_back);
    draw_shown_status_panel();
    swap_screens();
    stop_looping_sample();
}
