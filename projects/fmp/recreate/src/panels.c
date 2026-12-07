/* panels module helpers, verified against the original by test/test_catalog.py (gen_players.py). */
#include "machine.h"
#include "gfx.h"
#include "panels.h"
#include "text.h"
#include "misc.h"
#include "menu.h"
#include "scores.h"
#include "cargo.h"
#include "frame.h"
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

/* $1599C: what a weather layer can still build -- an unowned tank, crab or pontoon left in the table */
void count_reserve_units(uint8_t *image)
{
    wr16(image + RESERVE_HAS_TANK, 0);
    wr16(image + RESERVE_HAS_PONTOON, 0);
    wr16(image + RESERVE_HAS_CRAB, 0);
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        if (image[unit + UNIT_OWNER])
            continue;
        switch (image[unit + UNIT_TYPE]) {
        case TANK: wr16(image + RESERVE_HAS_TANK, 1); break;
        case CRAB: wr16(image + RESERVE_HAS_CRAB, 1); break;
        case PONTOON: wr16(image + RESERVE_HAS_PONTOON, 1); break;
        default: break;
        }
    }
}

/* $1A2AA: a two-digit value as digit sprites: tens at x, units 8 px right (the quotient and remainder of a
 * signed division, as `divs` gives them) */
void draw_number_sprites(uint8_t *image, int16_t value, int16_t x, int16_t y)
{
    draw_back_sprite(image, (int16_t)(value / 10), x, y, DIGIT_SPRITES);
    draw_back_sprite(image, (int16_t)(value % 10), (int16_t)(x + DIGIT_PIXELS), y, DIGIT_SPRITES);
}

/* $15C1A: the turn's time left, three digit sprites */
void draw_timer(uint8_t *image, int16_t x, int16_t y)
{
    draw_back_sprite(image, (int16_t)be16(image + TIMER_MINUTES), x, y, DIGIT_SPRITES);
    draw_back_sprite(image, (int16_t)be16(image + TIMER_TENS), (int16_t)(x + DIGIT_PIXELS), y, DIGIT_SPRITES);
    draw_back_sprite(image, (int16_t)be16(image + TIMER_SECONDS), (int16_t)(x + 2 * DIGIT_PIXELS), y, DIGIT_SPRITES);
}

/* $15C86: the action points shown -- left, less the pending move's cost, plus the bonus and the spent -- as
 * two digits (the original's own sum, in words) */
void draw_action_points(uint8_t *image, int16_t x, int16_t y)
{
    int16_t shown = (int16_t)(be16(image + ACTION_POINTS) - be16(image + PENDING_MOVE_COST) + be16(image + BONUS_ACTION_POINTS)
                              + be16(image + ACTION_POINTS_SPENT));
    draw_number_sprites(image, shown, x, y);
}

/* $15D4C: a bar `width` characters wide from cadre.pak's pieces: the left end at x, the right end at
 * x + (width - 1) * 8, then middles from x + 8 while the count, width - 3, stays >= 0 */
void draw_message_bar(uint8_t *image, int16_t x, int16_t y, int16_t width)
{
    draw_back_sprite(image, BAR_LEFT, x, y, CADRE_SPRITES);
    draw_back_sprite(image, BAR_RIGHT, (int16_t)((int16_t)((width - 1) << 3) + x), y, CADRE_SPRITES);
    width = (int16_t)(width - BAR_ENDS);
    for (x = (int16_t)(x + BAR_CHAR_PIXELS); width >= 0; width--, x = (int16_t)(x + BAR_CHAR_PIXELS))
        draw_back_sprite(image, BAR_MIDDLE, x, y, CADRE_SPRITES);
}

/* $15474: the panel frame at (x, y) and a swatch of the unit's slot's colour */
void draw_panel_frame(uint8_t *image, int16_t x, int16_t y, uint32_t unit)
{
    draw_back_sprite(image, PANEL_FRAME, x, y, PANEL_FRAME_SPRITES);
    int16_t colour = (int16_t)be16(image + PLAYER_COLOURS + 2u * image[unit + UNIT_SLOT]);
    fill_rect(image, (int16_t)(x + SWATCH_X0), (int16_t)(y + SWATCH_Y0), (int16_t)(x + SWATCH_X1), (int16_t)(y + SWATCH_Y1),
              colour);
}

/* $154E4: the frame, then a shot icon per shot the unit has left (its shots byte, compared unsigned) */
void draw_combat_unit_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit)
{
    draw_panel_frame(image, x, y, unit);
    y = (int16_t)(y + SHOTS_DY);
    x = (int16_t)(x + SHOTS_DX);
    for (uint16_t shot = 0; shot < image[unit + UNIT_SHOTS]; shot++, x = (int16_t)(x + SHOT_STEP))
        draw_back_sprite(image, PANEL_SHOT, x, y, SHOT_SPRITES);
}

/* A cargo slot's item at (x, y): ore as its own sprite, a unit as its type's (lowered by UNIT_SPRITE_DY + 1),
 * nothing for an empty slot. Returns the unit's type, 0 for ore or nothing. */
static uint8_t draw_cargo_item(uint8_t *image, uint8_t item, int16_t x, int16_t y)
{
    if (item >= ORE_FIRST) {
        draw_back_sprite(image, (int16_t)(item - ORE_FIRST), x, y, ORE_SPRITES);
        return 0;
    }
    if (!item)
        return 0;
    uint8_t type = image[be32(image + UNIT_TABLE_PTR) + ((uint32_t)item << UNIT_RECORD_SHIFT) + UNIT_TYPE];
    int16_t sprite = type == PONTOON ? PONTOON_SPRITE : (int16_t)((type - 1) * UNIT_SPRITE_STRIDE + UNIT_SPRITE_BASE);
    int16_t dy = (int16_t)be16(image + (UNIT_SPRITE_DY + (uint32_t)((int32_t)sprite * 2)));
    draw_back_sprite(image, sprite, x, (int16_t)(dy + y + 1), UNIT_SPRITES);
    return type;
}

/* $15542: the frame, then the crab's two cargo slots */
void draw_crab_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit)
{
    draw_panel_frame(image, x, y, unit);
    y = (int16_t)(y + CARGO_DY);
    for (int16_t slot = 0; slot < CRAB_SLOTS; slot++, x = (int16_t)(x + CARGO_STEP))
        draw_cargo_item(image, image[unit + UNIT_CARGO + (uint32_t)slot], x, y);
}

/* $15626: the frame, then -- only when the layer's first slot holds ore -- that ore and, in the next three
 * slots, a tank, a pontoon and a crab for what the reserve still has (count_reserve_units' flags) */
void draw_layer_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit)
{
    draw_panel_frame(image, x, y, unit);
    y = (int16_t)(y + CARGO_DY);
    uint8_t item = image[unit + UNIT_CARGO];
    if (item < ORE_FIRST)
        return;
    draw_back_sprite(image, (int16_t)(item - ORE_FIRST), x, y, ORE_SPRITES);
    const struct { uint32_t flag; int16_t sprite; } reserve[] = {
        {RESERVE_HAS_TANK, TANK_SPRITE}, {RESERVE_HAS_PONTOON, PONTOON_SPRITE}, {RESERVE_HAS_CRAB, CRAB_SPRITE},
    };
    for (uint32_t i = 0; i < sizeof reserve / sizeof reserve[0]; i++)
        if (be16(image + reserve[i].flag)) {
            int16_t dy = (int16_t)be16(image + (UNIT_SPRITE_DY + (uint32_t)(reserve[i].sprite * 2)));
            draw_back_sprite(image, reserve[i].sprite, (int16_t)(x + CARGO_STEP * (int16_t)(i + 1)), (int16_t)(y + dy),
                             UNIT_SPRITES);
        }
}

/* $15706: the frame, then the barge's four cargo slots; a crab or a layer aboard fills two of them, so the
 * next slot is skipped */
void draw_barge_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit)
{
    draw_panel_frame(image, x, y, unit);
    y = (int16_t)(y + CARGO_DY);
    for (int16_t slot = 0; slot < BARGE_SLOTS; slot++, x = (int16_t)(x + CARGO_STEP)) {
        uint8_t type = draw_cargo_item(image, image[unit + UNIT_CARGO + (uint32_t)slot], x, y);
        if (type == CRAB || type == LAYER) {
            slot++;
            x = (int16_t)(x + CARGO_STEP);
        }
    }
}

/* $15EB2: from board (col, row) on, a mark at the centre of each visible hex whose zone_overlay_map byte is
 * set: nine columns, an odd one 11 hexes across starting half a hex left, an even one 10 */
void draw_zone_overlay(uint8_t *image, int16_t col, int16_t row)
{
    uint32_t hex = be32(image + ZONE_OVERLAY_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row);   /* muls: a long */
    int16_t y = OVERLAY_TOP;
    for (int16_t column = col; column < (int16_t)(col + OVERLAY_COLUMNS); column++, y = (int16_t)(y + HEX_PIXELS_DOWN)) {
        int16_t across = (column & 1) ? OVERLAY_ROWS_ODD : OVERLAY_ROWS_EVEN, x = (column & 1) ? OVERLAY_ODD_X : 0;
        for (int16_t n = 0; n < across; n++, x = (int16_t)(x + HEX_PIXELS_ALONG))
            if (image[hex++])
                fill_rect(image, (int16_t)(x + ZONE_MARK_OFFSET), (int16_t)(y + ZONE_MARK_OFFSET), (int16_t)(x + ZONE_MARK_END),
                          (int16_t)(y + ZONE_MARK_END), ZONE_MARK_COLOUR);
        hex += (uint32_t)(BOARD_ROWS - across);
    }
}

/* $15804: the frame; in information mode a status bar (stuck or free); the hold's tally -- or, when
 * GAME_SETTING_A is set, an icon in its place and the tally the ore aboard alone -- as two digit sprites; then
 * four of the hold list's units from `first` */
void draw_astronef_panel(uint8_t *image, int16_t x, int16_t y, uint32_t unit, int16_t first)
{
    draw_panel_frame(image, x, y, unit);
    if (be16(image + ACTION_MODE) == MODE_INFORMATION)
        fill_rect(image, (int16_t)(x + ASTRONEF_BAR_X0), (int16_t)(y + ASTRONEF_BAR_Y0), (int16_t)(x + ASTRONEF_BAR_X1),
                  (int16_t)(y + ASTRONEF_BAR_Y1), image[unit + UNIT_FLAGS] & FLAG_STUCK ? ASTRONEF_STUCK_COLOUR : ASTRONEF_FREE_COLOUR);
    uint8_t slot = image[unit + UNIT_SLOT];
    uint32_t list = be32(image + PLAYER_UNIT_LISTS + 4u * slot);
    int16_t tally = (int16_t)be16(image + ORE_ABOARD + 2u * slot);
    if (be16(image + GAME_SETTING_A))
        draw_back_sprite(image, PANEL_SHOT, (int16_t)(x + ASTRONEF_ICON_X), (int16_t)(y + ASTRONEF_TALLY_Y), PANEL_FRAME_SPRITES);
    else
        tally = (int16_t)(be16(image + PLAYER_HOLD_COUNTS + 2u * slot) + be16(image + TURRETS_LEFT + 2u * slot) + 2 * tally + 1);
    wr16(image + TEXT_OPAQUE, 0);
    set_text_colours(image, ASTRONEF_TALLY_INK, ASTRONEF_TALLY_PAPER);
    draw_number_sprites(image, tally, (int16_t)(x + ASTRONEF_TALLY_X), (int16_t)(y + ASTRONEF_TALLY_Y));
    y = (int16_t)(y + CARGO_DY);
    for (int16_t i = first; i < (int16_t)(first + ASTRONEF_HOLD_SLOTS); i++, x = (int16_t)(x + CARGO_STEP)) {
        uint8_t member = image[list + (uint32_t)(int32_t)i];
        if (!member)
            continue;
        uint8_t type = image[be32(image + UNIT_TABLE_PTR) + ((uint32_t)member << UNIT_RECORD_SHIFT) + UNIT_TYPE];
        int16_t sprite = type == PONTOON ? PONTOON_SPRITE : (int16_t)((type - 1) * UNIT_SPRITE_STRIDE + UNIT_SPRITE_BASE);
        int16_t dy = (int16_t)be16(image + (UNIT_SPRITE_DY + (uint32_t)((int32_t)sprite * 2)));
        draw_back_sprite(image, sprite, x, (int16_t)(dy + y + 1), UNIT_SPRITES);
    }
}

/* $159FC: the panel, the current player's emblem (the last player's when it is past them), a sprite per
 * enabled button row (PANEL_BUTTONS_ENABLED), the bar of the astronefs it holds in their slots' colours, the
 * timer (or three blank digits), the action points, the turn number and the player's name */
void draw_status_panel(uint8_t *image, int16_t x, int16_t y, int16_t show_timer)
{
    FRAME_ARRAY(args, GPRINTF_LONG_ARG);
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER), players = (int16_t)be16(image + NUM_PLAYERS);
    draw_back_sprite(image, STATUS_FRAME, x, y, PANEL_FRAME_SPRITES);
    draw_back_sprite(image, (int16_t)((player < players ? player : players) - 1), (int16_t)(x + STATUS_EMBLEM_DX),
                     (int16_t)(y + STATUS_EMBLEM_DY), EMBLEM_SPRITES);
    for (int16_t line = 0; line < (int16_t)be16(image + PANEL_BUTTONS_ENABLED); line++)
        draw_back_sprite(image, (int16_t)(line + 1), x, (int16_t)(line * STATUS_LINE_STEP + y + STATUS_LINE_Y), PANEL_FRAME_SPRITES);
    int16_t owned = (int16_t)be16(image + (ASTRONEFS_OWNED + (uint32_t)((int32_t)player * 2)));
    if (owned) {
        int16_t width = (int16_t)(STATUS_BAR_WIDTH / owned), bar_x = (int16_t)(x + STATUS_BAR_X);
        for (int16_t n = 0; n < owned; n++, bar_x = (int16_t)(bar_x + width)) {
            uint32_t slot = OWNED_ASTRONEF_SLOTS + (uint32_t)((int32_t)player * OWNED_SLOTS_STRIDE + n * 2);
            int16_t colour = (int16_t)be16(image + (PLAYER_COLOURS + (uint32_t)((int32_t)(int16_t)be16(image + slot) * 2)));
            fill_rect(image, bar_x, (int16_t)(y + STATUS_BAR_Y0), (int16_t)(bar_x + width), (int16_t)(y + STATUS_BAR_Y1), colour);
        }
    }
    wr16(image + TEXT_OPAQUE, 0);
    set_text_colours(image, STATUS_TEXT_INK, STATUS_TEXT_PAPER);
    if (show_timer)
        draw_timer(image, (int16_t)(x + STATUS_TIMER_DX), (int16_t)(y + STATUS_TIMER_DY));
    else
        for (int16_t digit = 0; digit < 3; digit++)
            draw_back_sprite(image, 0, (int16_t)(x + STATUS_TIMER_DX + digit * DIGIT_PIXELS), (int16_t)(y + STATUS_TIMER_DY), DIGIT_SPRITES);
    draw_action_points(image, (int16_t)(x + STATUS_POINTS_DX), (int16_t)(y + STATUS_POINTS_DY));
    draw_turn_number(image, STATUS_TURN_X, STATUS_BOTTOM_Y);
    wr32(image + args, PLAYER_NAMES + (uint32_t)((int32_t)player << PLAYER_NAME_SHIFT));
    gprintf(image, STATUS_NAME_X, STATUS_BOTTOM_Y, be32(image + SCREEN_BACK_PTR), STATUS_NAME_FORMAT, args);
}

/* $1A19C: the unit's panel by its type (a crab's, barge's, layer's, astronef's, else the combat one); in
 * information mode, for anything but an astronef, the status bar and its owner's saved action points */
void draw_selected_unit_panel(uint8_t *image, int16_t x, int16_t y, int16_t unit_no, int16_t first)
{
    uint32_t unit = unit_record(image, unit_no);
    switch (image[unit + UNIT_TYPE]) {
    case CRAB: draw_crab_panel(image, x, y, unit); break;
    case BARGE: draw_barge_panel(image, x, y, unit); break;
    case LAYER: draw_layer_panel(image, x, y, unit); break;
    case ASTRONEF: draw_astronef_panel(image, x, y, unit, first); break;
    default: draw_combat_unit_panel(image, x, y, unit); break;
    }
    if (be16(image + ACTION_MODE) != MODE_INFORMATION || image[unit + UNIT_TYPE] == ASTRONEF)
        return;
    fill_rect(image, (int16_t)(x + ASTRONEF_BAR_X0), (int16_t)(y + ASTRONEF_BAR_Y0), (int16_t)(x + ASTRONEF_BAR_X1),
              (int16_t)(y + ASTRONEF_BAR_Y1), image[unit + UNIT_FLAGS] & FLAG_STUCK ? ASTRONEF_STUCK_COLOUR : ASTRONEF_FREE_COLOUR);
    draw_number_sprites(image, (int16_t)be16(image + SAVED_ACTION_POINTS + 2u * image[unit + UNIT_OWNER]), (int16_t)(x + ASTRONEF_TALLY_X),
                        (int16_t)(y + ASTRONEF_TALLY_Y));
}

/* $15F6A: the six edges, clockwise from the top vertex (x, y) */
void draw_hex_outline(uint8_t *image, int16_t x, int16_t y, int16_t colour)
{
    int16_t left = (int16_t)(x - HEX_HALF_WIDTH), right = (int16_t)(x + HEX_HALF_WIDTH);
    int16_t upper = (int16_t)(y + HEX_SHOULDER), lower = (int16_t)(y + HEX_HEIGHT - HEX_SHOULDER), bottom = (int16_t)(y + HEX_HEIGHT);
    draw_line(image, x, y, right, upper, colour);
    draw_line(image, right, upper, right, lower, colour);
    draw_line(image, right, lower, x, bottom, colour);
    draw_line(image, x, bottom, left, lower, colour);
    draw_line(image, left, lower, left, upper, colour);
    draw_line(image, left, upper, x, y, colour);
}

/* one sprite of the bank `bank_ptr` points at, on `screen` */
static void icon_sprite(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank_ptr)
{
    draw_sprite(image, index, x, y, screen, be32(image + bank_ptr));
}

/* a unit sprite, lowered by UNIT_SPRITE_DY[index] and `dy` more */
static void icon_unit_sprite(uint8_t *image, int16_t index, int16_t x, int16_t y, int16_t dy, uint32_t screen)
{
    int16_t lowered = (int16_t)(y + (int16_t)be16(image + UNIT_SPRITE_DY + 2u * (uint32_t)index) + dy);
    icon_sprite(image, index, x, lowered, screen, UNIT_SPRITES);
}

/* the sprite of a type facing `facing`: (type - 1) * 8 + facing */
static int16_t icon_index(int16_t type, int16_t facing)
{
    return (int16_t)(facing + (int16_t)((type - 1) * ICON_FACINGS_PER_TYPE));
}

/* $15004: unit `unit_no` (or ore, from ORE_FIRST) at (x, y) on `screen`, by type: a turret's base and gun (or its
 * wreck), a crab with up to two cargo beside it, a barge offset by its facing (the loaded sprite when it carries
 * anything), a layer with ore it carries, the pontoon, the astronef; the others by type and facing. All but the
 * pontoon and the turret then get their owner's colour dot (PLAYER_COLOURS by UNIT_SLOT), on `screen`. */
void draw_unit_icon(uint8_t *image, int16_t unit_no, int16_t x, int16_t y, uint32_t screen)
{
    if (unit_no >= ORE_FIRST) {
        icon_sprite(image, (int16_t)(unit_no - ORE_FIRST), x, y, screen, ORE_SPRITES);
        return;
    }
    int16_t dot_x = x, dot_y = y;
    uint32_t unit = unit_record(image, unit_no);
    int16_t type = image[unit + UNIT_TYPE], facing = image[unit + UNIT_FACING];
    switch (type) {
    case TURRET:
        icon_sprite(image, ICON_TURRET_BASE, x, y, screen, SHOT_SPRITES);
        if (image[unit + UNIT_FLAGS] & FLAG_DESTROYED)
            icon_sprite(image, ICON_TURRET_WRECK, x, y, screen, SHOT_SPRITES);
        else
            icon_unit_sprite(image, (int16_t)(facing + ICON_TURRET_TOP), x, y, 0, screen);
        break;
    case CRAB: {
        icon_unit_sprite(image, (int16_t)(facing + ICON_CRAB), x, y, 0, screen);
        int16_t spread = 0;
        if (image[unit + UNIT_CARGO] && image[unit + UNIT_CARGO + 1])
            x = (int16_t)(x - ICON_CARGO_SPREAD / 2), spread = ICON_CARGO_SPREAD;
        for (uint32_t slot = 0; slot < 2; slot++, x = (int16_t)(x + spread)) {
            uint8_t cargo = image[unit + UNIT_CARGO + slot];
            if (cargo >= ORE_FIRST) {
                icon_sprite(image, (int16_t)(cargo - ORE_FIRST), x, y, screen, ORE_SPRITES);
            } else if (cargo) {
                int16_t cargo_type = image[unit_record(image, cargo) + UNIT_TYPE];
                icon_unit_sprite(image, cargo_type == PONTOON ? ICON_PONTOON : icon_index(cargo_type, facing), x, y, ICON_CARGO_DY, screen);
            }
        }
        break;
    }
    case BARGE: {
        int loaded = 0;
        for (uint32_t slot = 0; slot < CARGO_SLOTS && !loaded; slot++)
            loaded = image[unit + UNIT_CARGO + slot] != 0;
        x = (int16_t)(x + (int8_t)image[BARGE_ICON_DX + (uint32_t)facing]);
        y = (int16_t)(y + (int8_t)image[BARGE_ICON_DY + (uint32_t)facing]);
        if (loaded)
            icon_sprite(image, facing, x, y, screen, SPRITE_BANK_2B110);
        else
            icon_sprite(image, (int16_t)(facing + ICON_BARGE_EMPTY), x, y, screen, UNIT_SPRITES);
        break;
    }
    case LAYER:
        icon_unit_sprite(image, (int16_t)(facing + ICON_LAYER), x, y, 0, screen);
        if (image[unit + UNIT_CARGO] >= ORE_FIRST)
            icon_sprite(image, (int16_t)(image[unit + UNIT_CARGO] - ORE_FIRST), x, y, screen, ORE_SPRITES);
        break;
    case PONTOON:
        icon_unit_sprite(image, ICON_PONTOON, x, y, 0, screen);
        break;
    case ASTRONEF:
        if (facing & 1)
            icon_sprite(image, ICON_ASTRONEF_ODD, x, (int16_t)(y - ICON_ASTRONEF_NUDGE), screen, SHOT_SPRITES);
        else
            icon_sprite(image, ICON_ASTRONEF_EVEN, (int16_t)(x - ICON_ASTRONEF_NUDGE), y, screen, SHOT_SPRITES);
        break;
    default:
        icon_unit_sprite(image, icon_index(type, facing), x, y, 0, screen);
    }
    if (type == PONTOON || type == TURRET)
        return;
    uint32_t back = be32(image + SCREEN_BACK_PTR);
    wr32(image + SCREEN_BACK_PTR, screen);
    fill_rect(image, (int16_t)(dot_x + OWNER_DOT_FROM), (int16_t)(dot_y + OWNER_DOT_FROM), (int16_t)(dot_x + OWNER_DOT_TO),
              (int16_t)(dot_y + OWNER_DOT_TO), (int16_t)be16(image + PLAYER_COLOURS + 2u * image[unit + UNIT_SLOT]));
    wr32(image + SCREEN_BACK_PTR, back);
}

/* $1490E: the units of the view from (first_col, first_row) on the back screen, column by column (a column is a
 * screen row of hexes), each hex its pontoon layer then what stands on it: a barge only at its own (head) hex,
 * and the astronefs held back and drawn last, over everything. The clip rows are opened to the whole screen. */
void draw_board_units(uint8_t *image, int16_t first_col, int16_t first_row)
{
    int16_t held_unit[MAX_PLAYERS], held_x[MAX_PLAYERS], held_y[MAX_PLAYERS], held = 0, y = VIEW_TOP_Y;
    set_clip_y(image, 0, VIEW_CLIP_BOTTOM);
    uint32_t hex = (uint32_t)((int32_t)first_col * BOARD_ROWS + first_row);   /* muls: the whole product */
    for (int16_t col = first_col; col < (int16_t)(first_col + VIEW_COLUMNS); col++, y = (int16_t)(y + VIEW_HEX_Y)) {
        int16_t rows = (int16_t)(VIEW_ROWS_EVEN + (col & 1)), x = (int16_t)(col & 1 ? -VIEW_ODD_SHIFT : 0);
        for (int16_t row = 0; row < rows; row++, hex++, x = (int16_t)(x + VIEW_HEX_X)) {
            uint8_t pontoon = image[be32(image + PONTOON_MAP_PTR) + hex], unit = image[be32(image + UNIT_MAP_PTR) + hex];
            if (pontoon)
                draw_unit_icon(image, pontoon, x, y, be32(image + SCREEN_BACK_PTR));
            if (!unit)
                continue;
            if (unit >= ASTRONEF_FIRST && unit <= ASTRONEF_LAST) {
                held_unit[held] = unit, held_x[held] = x, held_y[held] = y, held++;
                continue;
            }
            if (unit >= BARGE_FIRST && unit <= BARGE_LAST) {
                uint32_t barge = unit_record(image, unit);
                if ((int8_t)image[barge + UNIT_COL] != col || (int8_t)image[barge + UNIT_ROW] != (int16_t)(first_row + row))
                    continue;
            }
            draw_unit_icon(image, unit, x, y, be32(image + SCREEN_BACK_PTR));
        }
        hex += (uint32_t)(BOARD_ROWS - rows);
    }
    for (int16_t n = 0; n < held; n++)
        draw_unit_icon(image, held_unit[n], held_x[n], held_y[n], be32(image + SCREEN_BACK_PTR));
}

/* $1480A: when `to_buffer`, the view's terrain from `map` (a byte per hex) drawn into PAK_SCREEN_BUFFER -- the
 * same walk as draw_board_units, each hex a terrain tile and, while HEX_OVERLAY_ON, the overlay over it; then,
 * either way, the buffer copied to the back screen */
void draw_terrain(uint8_t *image, uint32_t map, int16_t first_col, int16_t first_row, int16_t to_buffer)
{
    if (to_buffer) {
        uint32_t back = be32(image + SCREEN_BACK_PTR);
        wr32(image + SCREEN_BACK_PTR, be32(image + PAK_SCREEN_BUFFER));
        set_clip_y(image, 0, VIEW_CLIP_BOTTOM);
        uint32_t hex = map + (uint32_t)((int32_t)first_col * BOARD_ROWS + first_row);   /* muls: the whole product */
        int16_t y = VIEW_TOP_Y;
        for (int16_t col = first_col; col < (int16_t)(first_col + VIEW_COLUMNS); col++, y = (int16_t)(y + VIEW_HEX_Y)) {
            int16_t rows = (int16_t)(VIEW_ROWS_EVEN + (col & 1)), x = (int16_t)(col & 1 ? -VIEW_ODD_SHIFT : 0);
            for (int16_t row = 0; row < rows; row++, hex++, x = (int16_t)(x + VIEW_HEX_X)) {
                uint32_t screen = be32(image + SCREEN_BACK_PTR);
                draw_tile32_aligned(image, image[hex], x, y, screen, be32(image + TERRAIN_TILES));
                if (be16(image + HEX_OVERLAY_ON))
                    draw_tile16_aligned(image, 0, x, y, screen, be32(image + HEX_OVERLAY_BANK));
            }
            hex += (uint32_t)(BOARD_ROWS - rows);
        }
        wr32(image + SCREEN_BACK_PTR, back);
    }
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
}

/* $1C1A0: the current view's terrain and units into PAK_SCREEN_BUFFER, the background of the move animations (and
 * by draw_terrain's tail, copied to the back screen) */
void render_view_to_buffer(uint8_t *image)
{
    int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 1);
    uint32_t back = be32(image + SCREEN_BACK_PTR);
    wr32(image + SCREEN_BACK_PTR, be32(image + PAK_SCREEN_BUFFER));
    draw_board_units(image, col, row);
    wr32(image + SCREEN_BACK_PTR, back);
}

/* $14FB8: the view's terrain and units, the status panel when it is shown, then the screens swapped */
void redraw_board(uint8_t *image)
{
    int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 1);
    draw_board_units(image, col, row);
    if (be16(image + STATUS_PANEL_SHOWN))
        draw_status_panel(image, (int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), 1);
    swap_screens(image);
}

/* $20C74: a shot at screen (x, y): the shot sound, then FIRE_TIMER frames (FIRE_TIMER re-read each pass) of the
 * board redrawn from the terrain buffer the first draw fills, the target (record 0) under the first frames and
 * cleared at the next, the frame's flash, the status panel when up, the screens swapped */
void animate_shot(uint8_t *image, int16_t x, int16_t y)
{
    int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
    wr16(image + SHOT_ANIMATING, 1);
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 1);
    sfx_08(image);
    wr16(image + FIRE_TIMER, FIRE_TIMER_START);
    for (int16_t frame = 0; frame < (int16_t)be16(image + FIRE_TIMER); frame++) {
        col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
        draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 0);
        draw_board_units(image, col, row);
        if (frame < SHOT_TARGET_FRAMES)
            draw_unit_icon(image, 0, x, y, be32(image + SCREEN_BACK_PTR));
        else if (frame == SHOT_TARGET_FRAMES)
            crt_memset(image, be32(image + UNIT_TABLE_PTR), 1u << UNIT_RECORD_SHIFT, 0);
        draw_sprite(image, frame, x, y, be32(image + SCREEN_BACK_PTR), be32(image + FLASH_SPRITES));
        if (be16(image + STATUS_PANEL_SHOWN))
            draw_status_panel(image, (int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), 1);
        swap_screens(image);
    }
    wr16(image + SHOT_ANIMATING, 0);
}

/* a press (a mouse button or a key) while a computer plays: what cuts the view's animations short */
static int skip_pressed(const uint8_t *image)
{
    return (image[MOUSE_BUTTONS] || image[LAST_KEY])
           && be16(image + (PLAYER_KIND + (uint32_t)((int32_t)(int16_t)be16(image + CURRENT_PLAYER) * 2)));
}

static int16_t axis_step(int16_t from, int16_t to)
{
    return from < to ? 1 : from > to ? -1 : 0;
}

/* $18382: the view scrolled from (col, row) to (to_col, to_row) a hex a frame, each axis stepping by its sign
 * until it arrives; a press while a computer plays stops it (1). The view is left where it stopped. */
int16_t scroll_view_to(uint8_t *image, int16_t col, int16_t row, int16_t to_col, int16_t to_row)
{
    int16_t col_step = axis_step(col, to_col), row_step = axis_step(row, to_row), stopped = 0;
    while (col != to_col || row != to_row) {
        draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 1);
        draw_board_units(image, col, row);
        if (col != to_col)
            col = (int16_t)(col + col_step);
        if (row != to_row)
            row = (int16_t)(row + row_step);
        swap_screens(image);
        if (skip_pressed(image)) {
            stopped = 1;
            break;
        }
    }
    wr16(image + VIEW_COL, (uint16_t)col);
    wr16(image + VIEW_ROW, (uint16_t)row);
    return stopped;
}

/* $18442: the landing marker (unit_no, orientation) moved from (x, y) along a path of pixel steps (step_xs /
 * step_ys, words, ended by PATH_STEP_END in step_xs), half a step a frame over the redrawn board, then the mouse
 * put at the end; when `skippable`, a press while a computer plays stops it (1) */
int32_t animate_path(uint8_t *image, int16_t x, int16_t y, int16_t unit_no, int16_t orientation, uint32_t step_xs,
                     uint32_t step_ys, int16_t skippable)
{
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), (int16_t)be16(image + VIEW_COL), (int16_t)be16(image + VIEW_ROW), 1);
    for (int16_t step = 0; (int16_t)be16(image + step_xs + 2u * (uint32_t)step) != PATH_STEP_END; step++)
        for (int16_t frame = 0; frame < PATH_FRAMES_PER_STEP; frame++) {
            int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
            draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 0);
            draw_board_units(image, col, row);
            draw_landing_marker(image, x, y, orientation, unit_no);
            x = (int16_t)(x + ((int16_t)be16(image + step_xs + 2u * (uint32_t)step) >> 1));
            y = (int16_t)(y + ((int16_t)be16(image + step_ys + 2u * (uint32_t)step) >> 1));
            swap_screens(image);
            if (skip_pressed(image) && skippable)
                return 1;
        }
    wr16(image + MOUSE_X, (uint16_t)x);
    wr16(image + MOUSE_Y, (uint16_t)y);
    return 0;
}

/* show_hex_terrain's wait for the key's release (LAST_KEY, which the IKBD interrupt writes) */
#define TERRAIN_KEY_UP_WAIT_PC 0x15e94u

/* $15DCE: the terrain class of (col, row) on the current map as its sprite in a small framed window in the
 * middle of a copy of the front screen, with a hex outline beside it, until the key is released; then the
 * board redrawn and the cursor shown */
void show_hex_terrain(uint8_t *image, int16_t col, int16_t row)
{
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    int16_t x = (SCREEN_PIXELS - TERRAIN_VIEW_WIDTH) / 2, y = (SCREEN_ROWS - TERRAIN_VIEW_HEIGHT) / 2;
    draw_message_bar(image, x, y, TERRAIN_VIEW_WIDTH >> CELL_SHIFT);
    uint8_t terrain = image[be32(image + MAP_CURRENT_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)];
    int16_t class = (int16_t)terrain_class(image, terrain);
    draw_sprite(image, (int16_t)be16(image + (TERRAIN_CLASS_SPRITES + (uint32_t)((int32_t)class * 2))), (int16_t)(x + TERRAIN_SPRITE_DX),
                (int16_t)(y + TERRAIN_SPRITE_DY), be32(image + SCREEN_BACK_PTR), be32(image + SPRITE_BANK_2AF04));
    draw_hex_outline(image, (int16_t)(x + TERRAIN_OUTLINE_DX), (int16_t)(y + TERRAIN_SPRITE_DY), 0);
    swap_screens(image);
    if (!sched_wait8(image, LAST_KEY, 0, TERRAIN_KEY_UP_WAIT_PC))
        return;
    redraw_board(image);
    set_mouse_hidden(image, 0);
}

/* $14EAC: a free look at the board with the status panel (moved left of LOOK_PANEL_MAX_X meanwhile) until a key
 * (1 for Return), a press (1 on the panel's LOOK_DONE_BUTTON) or the turn timer running out (1); the panel then
 * put back and the board redrawn. The original redraws until one comes: a case's static input ends the first. */
int16_t look_at_board(uint8_t *image)
{
    int16_t saved_x = (int16_t)be16(image + PANEL_X), done = 0;
    if ((int16_t)be16(image + PANEL_X) > LOOK_PANEL_MAX_X)
        wr16(image + PANEL_X, LOOK_PANEL_MAX_X);
    translate_rect_table((int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), image + PANEL_BUTTONS, image + PANEL_BUTTONS_TEMPLATE);
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), (int16_t)be16(image + VIEW_COL), (int16_t)be16(image + VIEW_ROW), 1);
    for (;;) {
        int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
        draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 0);
        draw_board_units(image, col, row);
        draw_status_panel(image, (int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), 0);
        swap_screens(image);
        if (image[LAST_KEY]) {
            done = image[LAST_KEY] == SCANCODE_RETURN;
            break;
        }
        uint16_t pressed;
        if (!select_poll(image, &pressed))
            break;                                     /* the kit's cap ran out: the case is void */
        if (pressed) {
            done = find_rect_at(image, (int16_t)be16(image + MOUSE_X), (int16_t)be16(image + MOUSE_Y), PANEL_BUTTONS) == LOOK_DONE_BUTTON;
            break;
        }
        if (be16(image + TIMER_EVENT)) {
            done = 1;
            break;
        }
    }
    wr16(image + PANEL_X, (uint16_t)saved_x);
    translate_rect_table(saved_x, (int16_t)be16(image + PANEL_Y), image + PANEL_BUTTONS, image + PANEL_BUTTONS_TEMPLATE);
    redraw_board(image);
    if (be16(image + TIMER_EVENT))
        done = 1;
    return done;
}

/* $1AFA0: the selected unit's panel dragged by the mouse while the button stays down (grabbed at (grab_x, grab_y)
 * on the board, `*x` / `*y` the panel's corner), the board and status panel redrawn under it each frame; then
 * *x snapped to PANEL_X_SNAP and the panel's rects moved with it */
void drag_unit_panel(uint8_t *image, int16_t unit_no, uint32_t x, uint32_t y, int16_t grab_x, int16_t grab_y, int16_t scroll)
{
    int16_t dx = (int16_t)(grab_x - (int16_t)be16(image + BOARD_SCROLL_X) - (int16_t)be16(image + x));
    int16_t dy = (int16_t)(grab_y - (int16_t)be16(image + BOARD_SCROLL_Y) - (int16_t)be16(image + y));
    set_mouse_hidden(image, 1);
    for (;;) {
        uint16_t pressed;
        if (!select_poll(image, &pressed))
            return;
        if (!pressed)
            break;
        wr16(image + x, (uint16_t)(be16(image + MOUSE_X) - dx));
        wr16(image + y, (uint16_t)(be16(image + MOUSE_Y) - dy));
        int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
        draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 0);
        draw_board_units(image, col, row);
        draw_status_panel(image, (int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), 1);
        draw_selected_unit_panel(image, (int16_t)be16(image + x), (int16_t)be16(image + y), unit_no, scroll);
        swap_screens(image);
    }
    wr16(image + x, be16(image + x) & PANEL_X_SNAP);
    set_mouse_hidden(image, 0);
    translate_rect_table((int16_t)be16(image + x), (int16_t)be16(image + y), image + be32(image + UNIT_PANEL_RECTS_PTR),
                         image + be32(image + ACTIVE_BUTTONS_PTR));
}

/* $1B08E: the status panel dragged likewise (grabbed at (grab_x, grab_y), `*x` / `*y` its corner) over the board --
 * or over the overview, with `overview` -- the selected unit's panel redrawn too when `unit_no` is set (and not on
 * the overview); then *x snapped and the panel's buttons moved with it */
void drag_status_panel(uint8_t *image, uint32_t x, uint32_t y, int16_t grab_x, int16_t grab_y, int16_t unit_x, int16_t unit_y,
                       int16_t unit_no, int16_t scroll, int16_t overview)
{
    int16_t dx = (int16_t)(grab_x - (int16_t)be16(image + BOARD_SCROLL_X) - (int16_t)be16(image + x));
    int16_t dy = (int16_t)(grab_y - (int16_t)be16(image + BOARD_SCROLL_Y) - (int16_t)be16(image + y));
    set_mouse_hidden(image, 1);
    for (;;) {
        uint16_t pressed;
        if (!select_poll(image, &pressed))
            return;
        if (!pressed)
            break;
        wr16(image + x, (uint16_t)(be16(image + MOUSE_X) - dx));
        wr16(image + y, (uint16_t)(be16(image + MOUSE_Y) - dy));
        if (!overview) {
            int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
            draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 0);
            draw_board_units(image, col, row);
        } else {
            draw_overview(image, 0);
        }
        if (unit_no && !overview)
            draw_selected_unit_panel(image, unit_x, unit_y, unit_no, scroll);
        draw_status_panel(image, (int16_t)be16(image + x), (int16_t)be16(image + y), 1);
        swap_screens(image);
    }
    wr16(image + x, be16(image + x) & PANEL_X_SNAP);
    set_mouse_hidden(image, 0);
    translate_rect_table((int16_t)be16(image + x), (int16_t)be16(image + y), image + PANEL_BUTTONS, image + PANEL_BUTTONS_TEMPLATE);
}

/* $1B184: a click at (x, y) on the selected unit's panel: buttons 5 / 6 scroll its list down / up within
 * 0..UNIT_LIST_SCROLL_MAX (forced while LIST_FORCE_SCROLL_DOWN / _UP is set), 7 drags the panel, 8 closes it (0 back,
 * else `selected`), 9 toggles bit 0 of GAME_SETTING_A's low byte */
int16_t handle_unit_panel_click(uint8_t *image, int16_t selected, uint32_t panel_x, uint32_t panel_y, uint32_t scroll, int16_t x,
                                int16_t y)
{
    int16_t button = find_rect_at(image, x, y, be32(image + UNIT_PANEL_RECTS_PTR));
    if (be16(image + LIST_FORCE_SCROLL_DOWN))
        button = UNIT_BUTTON_SCROLL_DOWN;
    else if (be16(image + LIST_FORCE_SCROLL_UP))
        button = UNIT_BUTTON_SCROLL_UP;
    switch (button) {
    case UNIT_BUTTON_SCROLL_DOWN:
        if ((int16_t)be16(image + scroll) > 0)
            wr16(image + scroll, (uint16_t)(be16(image + scroll) - 1));
        break;
    case UNIT_BUTTON_SCROLL_UP:
        if ((int16_t)be16(image + scroll) < UNIT_LIST_SCROLL_MAX)
            wr16(image + scroll, (uint16_t)(be16(image + scroll) + 1));
        break;
    case UNIT_BUTTON_DRAG:
        drag_unit_panel(image, selected, panel_x, panel_y, x, y, (int16_t)be16(image + scroll));
        break;
    case UNIT_BUTTON_CLOSE:
        selected = 0;
        break;
    case UNIT_BUTTON_TOGGLE:
        image[GAME_SETTING_A + 1] ^= 1;
        break;
    }
    return selected;
}

/* the unit's icon at (x, y) over the rendered view (PAK_SCREEN_BUFFER), the status panel when up, the screens swapped */
static void unit_move_frame(uint8_t *image, int16_t unit_no, int16_t x, int16_t y)
{
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
    draw_unit_icon(image, unit_no, x, y, be32(image + SCREEN_BACK_PTR));
    if (be16(image + STATUS_PANEL_SHOWN))
        draw_status_panel(image, (int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), 1);
    swap_screens(image);
}

/* the path hex `step`'s screen position */
static void path_hex_xy(uint8_t *image, uint32_t cols, uint32_t rows, int16_t step, int16_t *x, int16_t *y)
{
    uint32_t at = (uint32_t)(int32_t)step;
    *x = hex_screen_x(image, image[cols + at], image[rows + at]);
    *y = hex_screen_y(image, image[cols + at]);
}

/* $1C1E4: `unit_no` animated along `steps` hexes of a path (its columns and rows as byte arrays, `steps` + 1 hexes;
 * a barge one step fewer), over the view rendered to PAK_SCREEN_BUFFER, with the move sound looping (5 for a barge or
 * a boat, else 6). At each step the view recentres on a hex off screen, the unit turns a facing at a time towards the
 * next hex (UNIT_TURN_TABLE; a frame and MOVE_TURN_VSYNCS VBLs each), then slides there in MOVE_SLIDE_FRAMES frames
 * (UNIT_STEP_DX / DY, in half pixels). Then the board is redrawn with the unit at the path's end. */
void animate_unit_move(uint8_t *image, int16_t unit_no, int16_t steps, uint32_t cols, uint32_t rows)
{
    if (!steps)
        return;
    render_view_to_buffer(image);
    uint32_t unit = unit_record(image, unit_no);
    if (image[unit + UNIT_TYPE] == BARGE)
        steps--;
    sfx_loop(image, image[unit + UNIT_TYPE] == BARGE || image[unit + UNIT_TYPE] == BOAT ? MOVE_SFX_SHIP : MOVE_SFX_LAND);
    for (int16_t step = 0; step < steps; step++) {
        int16_t x, y;
        uint32_t at = (uint32_t)(int32_t)step, next = (uint32_t)(int32_t)(int16_t)(step + 1);
        path_hex_xy(image, cols, rows, step, &x, &y);
        if (x > MOVE_VIEW_X_MAX || x < MOVE_VIEW_MIN || y < MOVE_VIEW_MIN || y > MOVE_VIEW_Y_MAX) {
            center_view_on(image, image[cols + at], image[rows + at]);
            render_view_to_buffer(image);
        }
        path_hex_xy(image, cols, rows, step, &x, &y);
        int16_t facing = image[unit + UNIT_FACING];
        if (facing > FACINGS - 1)
            facing = 0;
        int16_t towards = hex_direction_to(image, image[cols + at], image[rows + at], image[cols + next], image[rows + next]);
        int16_t previous;
        do {
            previous = facing;
            facing = (int16_t)be16(image + (UNIT_TURN_TABLE + (uint32_t)((int32_t)facing * UNIT_TURN_ROW + (int32_t)towards * 2)));
            image[unit + UNIT_FACING] = (uint8_t)facing;
            if (facing != previous) {
                unit_move_frame(image, unit_no, x, y);
                for (int16_t vbl = 0; vbl < MOVE_TURN_VSYNCS; vbl++)
                    xbios_vsync(image);
            }
        } while (facing != towards);
        int16_t dx = (int16_t)be16(image + (UNIT_STEP_DX + (uint32_t)((int32_t)facing * 2)));
        int16_t dy = (int16_t)be16(image + (UNIT_STEP_DY + (uint32_t)((int32_t)facing * 2)));
        int16_t slide_x = 0, slide_y = 0;
        for (int16_t frame = 0; frame < MOVE_SLIDE_FRAMES; frame++) {
            slide_x = (int16_t)(slide_x + dx);
            slide_y = (int16_t)(slide_y + dy);
            unit_move_frame(image, unit_no, (int16_t)(x + (slide_x >> 1)), (int16_t)(y + (slide_y >> 1)));
        }
    }
    int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW), x, y;
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 1);
    draw_board_units(image, col, row);
    path_hex_xy(image, cols, rows, steps, &x, &y);
    draw_unit_icon(image, unit_no, x, y, be32(image + SCREEN_BACK_PTR));
    if (be16(image + STATUS_PANEL_SHOWN))
        draw_status_panel(image, (int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), 1);
    swap_screens(image);
    stop_looping_sample(image);
}
