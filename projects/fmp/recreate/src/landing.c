/* The landing and the deployment, native (batch 153): the initial ore, a human player's landing site and deployment,
 * the landing marker. The deployment's path, the astronef panel's buttons and the mode cursors are pinned; verified on
 * target by atari/splice/test_splice.py (gen_cargo.py and the landing batches). */
#include "machine.h"
#include "cargo.h"
#include "hex.h"
#include "gfx.h"
#include "panels.h"
#include "players.h"
#include "units.h"
#include "misc.h"
#include "menu.h"
#include "cursor.h"
#include "screen.h"
#include "sound.h"
#include "sched.h"
#include "sprites.h"
#include "ikbd.h"
#include "tos.h"
#include "board_view.h"
#include "fmp.h"
#include "fmp_at.h"
#include "regs.h"
#include "smooth_scroll.h"
#include "playfield.h"

/* the landing marker's path in from (0, DEPLOY_PATH_Y), pixel steps ended by PATH_STEP_END in the x list */
FMP_AT(0x2979e) const int16_t deploy_path_xs[DEPLOY_PATH_WORDS] = {
    56, 56, 32, 32, 32, 24, 24, -8, -24, -24, -32, -32, -24, -16, 0, 16, 24, 32, 32, 0, -16, -16, 0, PATH_STEP_END,
};
FMP_AT(0x297ce) const int16_t deploy_path_ys[DEPLOY_PATH_WORDS] = {
    56, 56, 8, 0, -8, -24, -32, -32, -24, -24, -8, 8, 24, 24, 24, 24, 16, 0, 16, -24, -16, 0, 16, PATH_STEP_END,
};
/* the astronef panel's buttons at (0, 0): the four hold entries, the scrolls, the drag, the close, the toggle */
FMP_AT(0x29276) const int16_t astronef_view_layout[ASTRONEF_VIEW_ENTRIES][RECT_ENTRY_WORDS] = {
    {0, 0, 31, 32, 63}, {1, 32, 63, 32, 63}, {2, 64, 95, 32, 63}, {3, 96, 127, 32, 63}, {UNIT_BUTTON_SCROLL_DOWN, 42, 60, 0, 31},
    {UNIT_BUTTON_SCROLL_UP, 61, 76, 0, 31}, {UNIT_BUTTON_DRAG, 23, 42, 0, 31}, {UNIT_BUTTON_CLOSE, 0, 22, 0, 31},
    {UNIT_BUTTON_TOGGLE, 77, 127, 0, 31}, {RECT_NONE, 0, 0, 0, 0},
};
FMP_AT(0x2aaae) int16_t astronef_view_buttons[ASTRONEF_VIEW_ENTRIES][RECT_ENTRY_WORDS];

/* $171C2: the ore on every hex of the player's landing zone is removed */
void clear_ore_in_zone(int16_t player)
{
    for (int16_t hex = 0; hex < BOARD_HEXES; hex++)
        if (landing_zone_map[hex] == (uint16_t)player && unit_map[hex] >= ORE_FIRST)
            unit_map[hex] = 0;
}

/* $17138: an ore item on every third hex of every third column (odd columns from row 2, to row 23; even
 * ones from row 0, to row 22), except on sea (terrain class 1 in map_normal) and off-board hexes */
void place_initial_ore(void)
{
    for (int16_t col = 0; col < BOARD_COLS; col += ORE_SPACING) {
        int16_t first = (col & 1) ? ORE_ODD_FIRST_ROW : 0, end = (col & 1) ? BOARD_ROWS : BOARD_ROWS - 1;
        for (int16_t row = first; row < end; row += ORE_SPACING) {
            int16_t hex = (int16_t)(col * BOARD_ROWS + row);
            if ((uint16_t)terrain_class(map_normal[hex]) == TERRAIN_SEA || (hex_flags[hex] & HEX_OFF_BOARD))
                continue;
            unit_map[hex] = ORE_FIRST;
        }
    }
}

/* $16F10: the astronef's hull at (x, y), a swatch of its slot's colour, and its three turrets: above, below
 * and left for orientation 0, else right, below-left and above-left */
void draw_landing_marker(int16_t x, int16_t y, int16_t orientation, int16_t unit_no)
{
    draw_sprite(LANDING_HULL, x, y, screen_back, shot_sprites);
    fill_rect((int16_t)(x + LANDING_SWATCH_LO), (int16_t)(y + LANDING_SWATCH_LO), (int16_t)(x + LANDING_SWATCH_HI),
              (int16_t)(y + LANDING_SWATCH_HI), player_colours[unit_record_at(unit_no)[UNIT_SLOT]]);
    static const int16_t offsets[2][TURRETS_PER_ASTRONEF][2] = {   /* (dx, dy) per turret, by orientation */
        {{LANDING_NEAR, -LANDING_ROW}, {LANDING_NEAR, LANDING_ROW}, {-LANDING_FAR, 0}},
        {{LANDING_FAR, 0}, {-LANDING_NEAR, LANDING_ROW}, {-LANDING_NEAR, -LANDING_ROW}},
    };
    const int16_t (*turrets)[2] = offsets[orientation != 0];
    for (int turret = 0; turret < TURRETS_PER_ASTRONEF; turret++)
        draw_sprite(LANDING_TURRET, (int16_t)(x + turrets[turret][0]), (int16_t)(y + turrets[turret][1]), screen_back, shot_sprites);
}

/* human_deploy's own wait: the Ctrl toggle's key release (a scheduled-write site) */
#define DEPLOY_CTRL_UP_WAIT_PC  0x17384u

/* a hold-list entry clicked while deploying: the carried unit built back into the hold at the list's end (a left
 * click on an empty entry), or the entry's unit loaded into the carried one (`alternate`: a right click carrying
 * something); carrying nothing, the entry's unit taken out of the hold (freed). The carried unit after. */
static int16_t deploy_list_click(uint8_t *list, int16_t entry, int16_t carried, int16_t alternate, int16_t player)
{
    uint8_t *cell = list + entry;
    if (!carried) {
        carried = *cell;
        if (carried) {
            *cell = 0;
            uint8_t *unit = unit_record_at(carried);
            unit[UNIT_FLAGS] = FLAG_FREE;
            unit[UNIT_TRANSPORTER] = unit[UNIT_TRANSPORTER + 1] = 0;   /* the original's clr.w */
        }
        return carried;
    }
    if (!alternate) {
        if (!*cell) {
            build_unit(list, carried, str_length((const char *)list), player);
            carried = 0;
        }
        return carried;
    }
    uint8_t item = *cell;
    if (item && !load_unit_into(item, unit_record_at(carried)))
        *cell = 0;
    return carried;
}

/* the deployed barge's two hexes taken: the unit map, its hexes, the step sound; the carried unit after (0) */
static int16_t place_deploy_barge(int16_t carried, uint8_t *unit, int16_t col, int16_t row, int16_t col2, int16_t row2)
{
    unit_map[board_index(col, row)] = (uint8_t)carried;
    unit[UNIT_COL] = (uint8_t)col;
    unit[UNIT_ROW] = (uint8_t)row;
    unit_map[board_index(col2, row2)] = (uint8_t)carried;
    unit[UNIT_COL2] = (uint8_t)col2;
    unit[UNIT_ROW2] = (uint8_t)row2;
    sfx_00();
    return 0;
}

/* the carried unit set down at (col, row) during the deployment; the carried unit after (0 once set down). In the
 * free mode (`free_mode`, the Ctrl toggle) anywhere can_drop_at allows -- a barge wherever its hex ahead is on the
 * board, its two hexes taken occupied or not;
 * else on `zone`'s own hexes clear of the type's barred bits (a crab carrying unit 2 takes the super tank's): a pontoon
 * or a boat only on the coast (check_coast_hex) -- a pontoon then marks its hex `zone`'s and falls on to the general
 * test -- a barge on two clear hexes free of units and pontoons, with the step sound. */
static int16_t deploy_drop(int16_t carried, int16_t col, int16_t row, int16_t zone, int16_t free_mode)
{
    uint8_t *unit = unit_record_at(carried);
    uint8_t type = unit[UNIT_TYPE];
    if (free_mode == 1) {
        if (type == BARGE) {
            int16_t facing = unit[UNIT_FACING], col2 = col, row2 = row;
            if (!(uint16_t)hex_step_on_board(col, row, facing))
                return carried;
            hex_neighbour(&col2, &row2, facing);
            return place_deploy_barge(carried, unit, col, row, col2, row2);
        }
        return can_drop_at(col, row, carried) ? 0 : carried;
    }
    int16_t barred = (int16_t)(unit_terrain_masks[type] | HEX_OCCUPIED);
    if (type == CRAB && (unit[UNIT_CARGO] == CRAB_HEAVY_CARGO_UNIT || unit[UNIT_CARGO + 1] == CRAB_HEAVY_CARGO_UNIT))
        barred = (int16_t)(unit_terrain_masks[SUPER_TANK] | HEX_OCCUPIED);
    if (type == PONTOON && (uint16_t)check_coast_hex(col, row, zone) && can_drop_at(col, row, carried)) {
        carried = 0;
        landing_zone_map[board_index(col, row)] = (uint8_t)zone;
    }
    if (type == BOAT) {
        if ((uint16_t)check_coast_hex(col, row, zone) && can_drop_at(col, row, carried))
            carried = 0;
        return carried;
    }
    if (type == BARGE) {
        int16_t facing = unit[UNIT_FACING], col2 = col, row2 = row;
        if (!(uint16_t)check_coast_hex(col, row, zone) || !(uint16_t)hex_step_on_board(col, row, facing))
            return carried;
        hex_neighbour(&col2, &row2, facing);
        if ((uint16_t)hex_flags_clear(col2, row2, barred) && (uint16_t)hex_flags_clear(col, row, barred)
            && !pontoon_map[board_index(col2, row2)] && !pontoon_map[board_index(col, row)]
            && !unit_map[board_index(col, row)] && !unit_map[board_index(col2, row2)])
            carried = place_deploy_barge(carried, unit, col, row, col2, row2);
        return carried;
    }
    if ((uint16_t)hex_flags_clear(col, row, barred) && landing_zone_map[board_index(col, row)] == (uint16_t)zone
        && can_drop_at(col, row, carried))
        carried = 0;
    return carried;
}

/* human_choose_landing's busy-waits on sample_playing once the astronef is down: the touchdown sound's, then the
 * step sound's (the original's re-reads of it) */
#define LANDING_TOUCHDOWN_WAIT_PC 0x16eaau
#define LANDING_STEP_WAIT_PC      0x16ed0u

static int land_or_mountain(int16_t col, int16_t row)
{
    int16_t class = (int16_t)terrain_class(map_current[board_index(col, row)]);
    return class == TERRAIN_LAND || class == TERRAIN_MOUNTAIN;
}

/* the astronef at (col, row) facing `orientation` has its three turrets' hexes (directions orientation, +2, +4) on
 * the board, in `zone`, off the board's rim (LANDING_COL_* / LANDING_ROW_*) and land or mountain. The direction is
 * the original's d4, which the caller's loop leaves there (include/regs.h): the shadow follows it. */
static int turrets_fit(int16_t col, int16_t row, int16_t orientation, uint8_t zone)
{
    int16_t dir;
    for (dir = orientation; dir < orientation + LANDING_TURRET_SPAN; dir += 2) {
        reg_word(&fmp_regs.d4, dir);
        if (!(uint16_t)hex_step_on_board(col, row, dir))
            return 0;
        int16_t turret_col = col, turret_row = row;
        hex_neighbour(&turret_col, &turret_row, dir);
        int16_t odd = turret_col & 1;
        if (landing_zone_map[board_index(turret_col, turret_row)] != zone
            || turret_col < LANDING_COL_FIRST || turret_col > LANDING_COL_LAST
            || turret_row < LANDING_ROW_FIRST + odd || turret_row > LANDING_ROW_LAST + odd
            || !land_or_mountain(turret_col, turret_row))
            return 0;
    }
    reg_word(&fmp_regs.d4, dir);                 /* where the loop ends */
    return 1;
}

/* the astronef and its turrets (`turrets`: their three unit numbers) set on the unit map around (col, row) */
static void place_astronef(int16_t astronef_no, const int16_t *turrets, int16_t col, int16_t row, int16_t orientation)
{
    unit_map[board_index(col, row)] = (uint8_t)astronef_no;
    uint8_t *astronef = unit_record_at(astronef_no);
    astronef[UNIT_COL] = (uint8_t)col;
    astronef[UNIT_ROW] = (uint8_t)row;
    astronef[UNIT_FACING] = (uint8_t)orientation;
    for (int16_t turret = 0; turret < TURRETS_PER_ASTRONEF; turret++) {
        int16_t turret_col = col, turret_row = row;
        hex_neighbour(&turret_col, &turret_row, (int16_t)(orientation + 2 * turret));
        unit_map[board_index(turret_col, turret_row)] = (uint8_t)turrets[turret];
        uint8_t *unit = unit_record_at(turrets[turret]);
        unit[UNIT_COL] = (uint8_t)turret_col;
        unit[UNIT_ROW] = (uint8_t)turret_row;
    }
}

/* sample_playing read at `site` until it is 0 (1) or a right click comes first (0); -1 when the kit's cap ran out */
static int landing_sound_ends(uint32_t site)
{
    for (;;) {
        uint16_t playing, pressed;
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&sample_playing), site, &playing))
            return -1;
        if (!playing)
            return 1;
        if (!select_poll(&pressed))
            return -1;
        if (pressed == SELECT_RIGHT)
            return 0;
    }
}

/* $16ACE: a human player's landing site, chosen on the board: the overview first (minimap_show_zones set), then the
 * astronef descends (the looping sound, the view scrolled from (0, 0), the landing path) and follows the mouse as
 * its landing marker, a frame a pass, with the zones drawn while a left click fails. A right click turns it
 * (orientation 0 / 1, the low loop held a moment); a left click lands it on the hex under it when that hex is land or
 * mountain in a zone nobody took (landing_site_taken) and its turrets fit there (turrets_fit). Landed, it and its
 * turrets go on the unit map, the board is drawn once more, and the touchdown sound, then the step sound, are let
 * play out (a right click cuts either wait short). The zone landed in. Hotkeys and the edge scroll as on the board.
 * The original leaves its caller's d4 untouched up to the overview, which reads it uncleared (include/regs.h), and
 * the hotkeys' overview reads it too: the caller's at first, then what the loop leaves in it -- the turn's delay
 * count, a failed landing's turret direction. */
static int16_t choose_landing(int16_t astronef_no, const int16_t *turrets);

int16_t human_choose_landing(int16_t astronef_no, const int16_t *turrets)
{
    int16_t zone;
    KEEPING_REG(fmp_regs.d4, zone = choose_landing(astronef_no, turrets));   /* the original's movem */
    return zone;
}

#ifndef FMP_PINNED
/* the release build's slide of the step edge_scroll asked for (scroll_cols, scroll_rows), before the view takes it */
static void slide_by_scroll(slide_extras *extras, void *context)
{
    smooth_scroll(view_col, view_row, (int16_t)(view_col + scroll_cols), (int16_t)(view_row + scroll_rows), extras, context);
}

struct marker { int16_t x, y, orientation, astronef_no; };

/* choose_landing's smooth scroll frames (the release build's): the landing marker over the units, where it stands */
static void slide_marker(void *context, enum slide_layer layer)
{
    const struct marker *marker = context;
    if (layer == SLIDE_OVER_UNITS)
        draw_landing_marker(marker->x, marker->y, marker->orientation, marker->astronef_no);
}
#endif

static int16_t choose_landing(int16_t astronef_no, const int16_t *turrets)
{
    build_zone_overlay();
    if (!select_released_polled())
        return 0;
    int16_t orientation = 0, placed = 0, zone = 0;
    set_mouse_hidden(0);
    minimap_show_zones = 1;
    overview_screen();
    set_mouse_hidden(1);
    sfx_12();
    scroll_view_to(0, 0, view_col, view_row);
    animate_path(0, DEPLOY_PATH_Y, astronef_no, orientation, deploy_path_xs, deploy_path_ys, 1);
    draw_terrain(map_current, view_col, view_row, 1);
    for (;;) {
        int16_t x = mouse_x, y = mouse_y;
        int16_t redraw = (int16_t)handle_hotkeys();
        if (redraw)
            set_mouse_hidden(1);
        scroll_rows = 0;
        scroll_cols = 0;
        if (edge_scroll(x, y))
            redraw = 1;
#ifndef FMP_PINNED
        struct marker marker = {x, y, orientation, astronef_no};
        slide_by_scroll(slide_marker, &marker);
#endif
        view_row = (int16_t)(view_row + scroll_rows);
        view_col = (int16_t)(view_col + scroll_cols);
        uint16_t pressed;
        if (!select_poll(&pressed))
            return zone;
        if (pressed == SELECT_RIGHT) {
            orientation ^= 1;
            stop_looping_sample();
            sfx_12_b();
            for (int16_t n = 0; n < LANDING_TURN_VSYNCS; n++)
                xbios_vsync();
            fmp_regs.d4 = LANDING_TURN_VSYNCS;   /* the count, in d4 from a moveq #0 */
            stop_looping_sample();
            sfx_12();
        }
        if (!select_poll(&pressed))
            return zone;
        int16_t hide_zones = 1;
        if (pressed == SELECT_LEFT) {
            hide_zones = 0;
            int16_t col, row;
            hex_at_screen((int16_t)(x + LANDING_HOT_SPOT), (int16_t)(y + LANDING_HOT_SPOT), view_col, &col, &row);
            if (land_or_mountain(col, row)) {
                zone = landing_zone_map[board_index(col, row)];
                if (!(uint16_t)landing_site_taken(zone) && turrets_fit(col, row, orientation, (uint8_t)zone)) {
                    stop_looping_sample();
                    sfx_12_short();
                    place_astronef(astronef_no, turrets, col, row, orientation);
                    placed = hide_zones = 1;
                }
            }
        }
        int16_t col = view_col, row = view_row;
        draw_terrain(map_current, col, row, redraw);
        if (!hide_zones)
            draw_zone_overlay(col, row);
        draw_board_units(col, row);
        if (placed) {
            swap_screens();
            copy_32000_bytes(screen_front, screen_back);
            if (landing_sound_ends(LANDING_TOUCHDOWN_WAIT_PC) == 1) {
                sfx_04();
                landing_sound_ends(LANDING_STEP_WAIT_PC);
            }
            return zone;
        }
        draw_landing_marker(x, y, orientation, astronef_no);
        swap_screens();
    }
}

struct deploy_frame { int16_t astronef_no, panel_x, panel_y, scroll, carried, shown, x, y; };

/* human_deploy's pass over the units: the astronef's panel (unless the turn's time is up) and the status panel when
 * shown, the carried unit at the pointer (the pointer hidden while one is carried). `slide`: a smooth scroll's
 * in-between frame (the release build's), drawing only, the pointer left as it is. `unseen` (the STE's glide, which
 * hides them: include/playfield.h): the pointer as ever, nothing drawn -- the usual screens draw it all after */
static void draw_deploy_over_units(const struct deploy_frame *frame, int slide, int unseen)
{
    if (status_panel_shown && !unseen) {
        if (!timer_event)
            draw_astronef_panel(frame->panel_x, frame->panel_y, unit_record_at(frame->astronef_no), frame->scroll);
        draw_status_panel(panel_x, panel_y, 1);
    }
    if (frame->carried) {
        if (!slide && !frame->shown)
            set_mouse_hidden(1);
        if (!unseen)
            draw_unit_icon(frame->carried, (int16_t)(frame->x - DEPLOY_ICON_OFFSET - board_scroll_x),
                           (int16_t)(frame->y - DEPLOY_ICON_OFFSET - board_scroll_y), screen_back);
    } else if (!slide && frame->shown) {
        set_mouse_hidden(0);
    }
}

#ifndef FMP_PINNED
/* human_deploy's smooth scroll frames (the release build's): the zones under the units, the panels and the carried
 * unit over them */
static void slide_deploy(void *context, enum slide_layer layer)
{
    if (layer == SLIDE_UNDER_UNITS)
        draw_zone_overlay(view_col, view_row);
    else
        draw_deploy_over_units((const struct deploy_frame *)context, 1, 0);
}
#endif

#if !defined(FMP_PINNED) && defined(FMP_STE)
/* the STE playfield's pass (include/playfield.h): the zones under the units, and the panels' and the carried unit's
 * state changed as the usual drawing changes it (themselves hidden while the board glides) */
static void deploy_layers(void *context, enum slide_layer layer)
{
    if (layer == SLIDE_UNDER_UNITS)
        draw_zone_overlay(view_col, view_row);
    else if (layer == SLIDE_ON_SCREEN)
        draw_deploy_over_units((const struct deploy_frame *)context, 0, 1);
}
#endif

/* $17246: a human player deploys its hold around the astronef, a frame a pass until the turn timer's event (set by
 * the timer, or by the look button when it ends with 1): the board with the zones drawn, the astronef's panel (its
 * hold list, scrolled) and the status panel; the carried unit drawn at the mouse. Panel buttons 0-3 take a list
 * entry (deploy_list_click), 5 / 6 scroll it, 7 drags the panel, 8 (or Esc) looks at the board; Tab and Return pick
 * rows 5 / 6 too. A board click picks a unit up (pick_up_at) or sets the carried one down (deploy_drop); Ctrl toggles
 * the free mode; a right click off the panel rotates a carried barge. At the end a carried unit goes back into the
 * hold. */
void human_deploy(int16_t player, int16_t zone)
{
    if (!select_released_polled())
        return;
    set_mouse_cursor_shape(CURSOR_SHAPE_CUSTOM, mode_cursor_shapes[MODE_MOVE]);
    set_mouse_hidden(0);
    uint8_t *list = player_unit_lists[player];
    int16_t astronef_no = player_astronef[player];
    player_hold_counts[player] = count_unit_list(list);
    int16_t col = view_col, row = view_row;
    draw_terrain(map_current, col, row, 1);
    draw_zone_overlay(col, row);
    draw_board_units(col, row);
    if (status_panel_shown)
        draw_status_panel(panel_x, panel_y, 1);
    swap_screens();
    int16_t panel[2] = {0, 0};                         /* the astronef panel's corner: x, then y (drag_unit_panel's refs) */
    int16_t scroll = 0, shown = 0, carried = 0, free_mode = 0;
    translate_rect_table(0, 0, (uint8_t *)astronef_view_buttons, (const uint8_t *)astronef_view_layout);
    unit_panel_rects = astronef_view_buttons[0];
    active_buttons = astronef_view_layout[0];
    status_panel_shown = 1;
    timer_event = 0;
    for (;;) {
        int16_t x = (int16_t)(mouse_x + board_scroll_x), y = (int16_t)(mouse_y + board_scroll_y);
#if !defined(FMP_PINNED) && defined(FMP_STE)
        struct deploy_frame now = {astronef_no, panel[0], panel[1], scroll, carried, shown, x, y};
        playfield_settle_on_input(slide_deploy, &now);   /* a key or a click acts on the board shown */
#endif
        int16_t redraw;
        CALL_WITH_REG_WORD(fmp_regs.d4, x, redraw = (int16_t)handle_hotkeys());   /* the original's x is in d4 */
        uint16_t polled;
        if (!select_poll(&polled))
            return;
        int16_t input = (int16_t)polled, dispatch = 0, act = 1;
        switch (last_key) {
        case DEPLOY_KEY_FREE_MODE:
            free_mode ^= 1;
            if (!sched_wait8(LOW_MEMORY, ADDRESS_OF(&last_key), 0, DEPLOY_CTRL_UP_WAIT_PC))
                return;
            break;
        case DEPLOY_KEY_SCROLL_DOWN: input = UNIT_BUTTON_SCROLL_DOWN, dispatch = 1; break;
        case DEPLOY_KEY_SCROLL_UP:   input = UNIT_BUTTON_SCROLL_UP, dispatch = 1; break;
        case DEPLOY_KEY_LOOK:        input = UNIT_BUTTON_CLOSE, dispatch = 1; break;
        }
        int16_t alternate = 0;
        if (!dispatch) {
            if (input == SELECT_RIGHT && carried)
                input = SELECT_LEFT, alternate = 1;
            if (input != SELECT_LEFT)
                act = 0;
            else
                input = find_rect_at(x, y, astronef_view_buttons[0]);
        }
        if (act) {
            if (input >= 0 && status_panel_shown) {
                if (input < HOLD_SLOT_BUTTONS)
                    carried = deploy_list_click(list, (int16_t)(scroll + input), carried, alternate, player);
                else if (input == UNIT_BUTTON_SCROLL_DOWN && scroll > 0)
                    scroll--;
                else if (input == UNIT_BUTTON_SCROLL_UP && scroll < HOLD_LIST_LAST)
                    scroll++;
                else if (input == UNIT_BUTTON_DRAG && !carried)
                    drag_unit_panel(astronef_no, &panel[0], &panel[1], x, y, scroll);
                else if (input == UNIT_BUTTON_CLOSE) {
                    if (!input_released_polled())
                        return;
                    if (look_at_board())
                        timer_event = 1;
                }
            } else if ((int16_t)polled == SELECT_RIGHT) {
                if (carried)
                    rotate_barge(carried);
            } else {
                int16_t hex_col, hex_row;
                hex_at_screen(x, y, view_col, &hex_col, &hex_row);
                carried = carried ? deploy_drop(carried, hex_col, hex_row, zone, free_mode) : pick_up_at(hex_col, hex_row, player);
            }
            if (!select_released_polled())
                return;
        }
        scroll_cols = 0;
        scroll_rows = 0;
        int16_t moved = edge_scroll(x, y);
#if !defined(FMP_PINNED) && defined(FMP_STE)
        moved = playfield_edge_step(moved);          /* the STE's glide: the step waits, or takes two hexes */
#endif
        redraw = (int16_t)(redraw + moved);
        struct deploy_frame frame = {astronef_no, panel[0], panel[1], scroll, carried, shown, x, y};
#ifndef FMP_PINNED
        int16_t from_col = view_col, from_row = view_row;
#endif
        view_col = (int16_t)(view_col + scroll_cols);
        view_row = (int16_t)(view_row + scroll_rows);
#if !defined(FMP_PINNED) && defined(FMP_STE)
        if (!timer_event && playfield_pass(from_col, from_row, 0, deploy_layers, &frame)) {
            shown = carried;                         /* the pointer's state as the usual pass leaves it */
            continue;                                /* (the usual screens' terrain left behind: panels.h's terrain_stale) */
        }
#endif
#ifndef FMP_PINNED
        smooth_scroll(from_col, from_row, view_col, view_row, slide_deploy, &frame);   /* the release build's slide */
#endif
        col = view_col;
        row = view_row;
        draw_terrain(map_current, col, row, redraw);
        draw_zone_overlay(col, row);
        draw_board_units(col, row);
        draw_deploy_over_units(&frame, 0, 0);
        shown = carried;
        swap_screens();
        if (timer_event) {
            timer_event = 0;
            if (carried)
                build_unit(list, carried, str_length((const char *)list), player);
            return;
        }
    }
}
