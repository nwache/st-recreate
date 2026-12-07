/* landing module helpers, verified against the original by test/test_catalog.py (gen_cargo.py). */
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
#include "frame.h"
#include "tos.h"
#include "board_view.h"
#include "fmp.h"
#include "regs.h"

/* $171C2: the ore on every hex of the player's landing zone is removed */
void clear_ore_in_zone(uint8_t *image, int16_t player)
{
    uint32_t zone = be32(image + LANDING_ZONE_MAP_PTR), units = be32(image + UNIT_MAP_PTR);
    for (int16_t hex = 0; hex < BOARD_HEXES; hex++)
        if (image[zone + (uint32_t)hex] == (uint16_t)player && image[units + (uint32_t)hex] >= ORE_FIRST)
            image[units + (uint32_t)hex] = 0;
}

/* $17138: an ore item on every third hex of every third column (odd columns from row 2, to row 23; even
 * ones from row 0, to row 22), except on sea (terrain class 1 in map_normal) and off-board hexes */
void place_initial_ore(uint8_t *image)
{
    uint32_t terrain = be32(image + MAP_NORMAL_PTR), flags = be32(image + HEX_FLAGS_PTR);
    uint32_t units = be32(image + UNIT_MAP_PTR);
    for (int16_t col = 0; col < BOARD_COLS; col += ORE_SPACING) {
        int16_t first = (col & 1) ? ORE_ODD_FIRST_ROW : 0, end = (col & 1) ? BOARD_ROWS : BOARD_ROWS - 1;
        for (int16_t row = first; row < end; row += ORE_SPACING) {
            uint32_t hex = (uint32_t)(col * BOARD_ROWS + row);
            if ((uint16_t)terrain_class(image, image[terrain + hex]) == TERRAIN_SEA
                || (be16(image + flags + hex * HEX_FLAG_BYTES) & HEX_OFF_BOARD))
                continue;
            image[units + hex] = ORE_FIRST;
        }
    }
}

/* $16F10: the astronef's hull at (x, y), a swatch of its slot's colour, and its three turrets: above, below
 * and left for orientation 0, else right, below-left and above-left */
void draw_landing_marker(uint8_t *image, int16_t x, int16_t y, int16_t orientation, int16_t unit_no)
{
    draw_back_sprite(image, LANDING_HULL, x, y, SHOT_SPRITES);
    uint8_t slot = image[unit_record(image, unit_no) + UNIT_SLOT];
    fill_rect(image, (int16_t)(x + LANDING_SWATCH_LO), (int16_t)(y + LANDING_SWATCH_LO), (int16_t)(x + LANDING_SWATCH_HI),
              (int16_t)(y + LANDING_SWATCH_HI), (int16_t)be16(image + PLAYER_COLOURS + 2u * slot));
    static const int16_t offsets[2][3][2] = {                  /* (dx, dy) per turret, by orientation */
        {{LANDING_NEAR, -LANDING_ROW}, {LANDING_NEAR, LANDING_ROW}, {-LANDING_FAR, 0}},
        {{LANDING_FAR, 0}, {-LANDING_NEAR, LANDING_ROW}, {-LANDING_NEAR, -LANDING_ROW}},
    };
    const int16_t (*turrets)[2] = offsets[orientation != 0];
    for (int turret = 0; turret < 3; turret++)
        draw_back_sprite(image, LANDING_TURRET, (int16_t)(x + turrets[turret][0]), (int16_t)(y + turrets[turret][1]), SHOT_SPRITES);
}

/* human_deploy's own wait: the Ctrl toggle's key release (a scheduled-write site) */
#define DEPLOY_CTRL_UP_WAIT_PC  0x17384u

/* a hold-list entry clicked while deploying: the carried unit built back into the hold at the list's end (a right
 * click on an empty entry), or the entry's unit loaded into the carried one (`alternate`: a left click carrying
 * something); carrying nothing, the entry's unit taken out of the hold (freed). The carried unit after. */
static int16_t deploy_list_click(uint8_t *image, uint32_t list, int16_t entry, int16_t carried, int16_t alternate, int16_t player)
{
    uint32_t cell = list + (uint32_t)(int32_t)entry;
    if (!carried) {
        carried = image[cell];
        if (carried) {
            image[cell] = 0;
            uint32_t unit = unit_record(image, carried);
            image[unit + UNIT_FLAGS] = FLAG_FREE;
            wr16(image + unit + UNIT_TRANSPORTER, 0);
        }
        return carried;
    }
    if (!alternate) {
        if (!image[cell]) {
            build_unit(image, list, carried, str_length((const char *)(image + list)), player);
            carried = 0;
        }
        return carried;
    }
    uint8_t item = image[cell];
    if (item && !load_unit_into(image, item, unit_record(image, carried)))
        image[cell] = 0;
    return carried;
}

/* the deployed barge's two hexes taken: the unit map, its hexes, the step sound; the carried unit after (0) */
static int16_t place_deploy_barge(uint8_t *image, int16_t carried, uint32_t unit, int16_t col, int16_t row, int16_t col2, int16_t row2)
{
    image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)] = (uint8_t)carried;
    image[unit + UNIT_COL] = (uint8_t)col;
    image[unit + UNIT_ROW] = (uint8_t)row;
    image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col2 * BOARD_ROWS + row2)] = (uint8_t)carried;
    image[unit + UNIT_COL2] = (uint8_t)col2;
    image[unit + UNIT_ROW2] = (uint8_t)row2;
    sfx_00(image);
    return 0;
}

static uint8_t *board_cell(uint8_t *image, uint32_t map_ptr, int16_t col, int16_t row)
{
    return image + be32(image + map_ptr) + (uint32_t)((int32_t)col * BOARD_ROWS + row);
}

static uint8_t deploy_map(uint8_t *image, uint32_t map_ptr, int16_t col, int16_t row)
{
    return *board_cell(image, map_ptr, col, row);
}

/* the carried unit set down at (col, row) during the deployment; the carried unit after (0 once set down). In the
 * free mode (`free_mode`, the Ctrl toggle) anywhere can_drop_at allows (a barge needs its hex ahead on the board);
 * else on `zone`'s own hexes clear of the type's barred bits (a crab carrying unit 2 takes the super tank's): a pontoon
 * or a boat only on the coast (check_coast_hex) -- a pontoon then marks its hex `zone`'s and falls on to the general
 * test -- a barge on two clear hexes free of units and pontoons, with the step sound. */
static int16_t deploy_drop(uint8_t *image, int16_t carried, int16_t col, int16_t row, int16_t zone, int16_t free_mode)
{
    uint32_t unit = unit_record(image, carried);
    uint8_t type = image[unit + UNIT_TYPE];
    if (free_mode == 1) {
        if (type == BARGE) {
            int16_t facing = image[unit + UNIT_FACING], col2 = col, row2 = row;
            if (!(uint16_t)hex_step_on_board(image, col, row, facing))
                return carried;
            hex_neighbour(image, &col2, &row2, facing);
            return place_deploy_barge(image, carried, unit, col, row, col2, row2);
        }
        return can_drop_at(image, col, row, carried) ? 0 : carried;
    }
    int16_t barred = (int16_t)(be16(image + TYPE_BARRED_HEX_FLAGS + 2u * type) | HEX_OCCUPIED);
    if (type == CRAB && (image[unit + UNIT_CARGO] == CRAB_HEAVY_CARGO_UNIT || image[unit + UNIT_CARGO + 1] == CRAB_HEAVY_CARGO_UNIT))
        barred = (int16_t)(be16(image + TYPE_BARRED_HEX_FLAGS + 2u * SUPER_TANK) | HEX_OCCUPIED);
    if (type == PONTOON && (uint16_t)check_coast_hex(image, col, row, zone) && can_drop_at(image, col, row, carried)) {
        carried = 0;
        image[be32(image + LANDING_ZONE_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)] = (uint8_t)zone;
    }
    if (type == BOAT) {
        if ((uint16_t)check_coast_hex(image, col, row, zone) && can_drop_at(image, col, row, carried))
            carried = 0;
        return carried;
    }
    if (type == BARGE) {
        int16_t facing = image[unit + UNIT_FACING], col2 = col, row2 = row;
        if (!(uint16_t)check_coast_hex(image, col, row, zone) || !(uint16_t)hex_step_on_board(image, col, row, facing))
            return carried;
        hex_neighbour(image, &col2, &row2, facing);
        if ((uint16_t)hex_flags_clear(image, col2, row2, barred) && (uint16_t)hex_flags_clear(image, col, row, barred)
            && !deploy_map(image, PONTOON_MAP_PTR, col2, row2) && !deploy_map(image, PONTOON_MAP_PTR, col, row)
            && !deploy_map(image, UNIT_MAP_PTR, col, row) && !deploy_map(image, UNIT_MAP_PTR, col2, row2))
            carried = place_deploy_barge(image, carried, unit, col, row, col2, row2);
        return carried;
    }
    if ((uint16_t)hex_flags_clear(image, col, row, barred) && deploy_map(image, LANDING_ZONE_MAP_PTR, col, row) == (uint16_t)zone
        && can_drop_at(image, col, row, carried))
        carried = 0;
    return carried;
}

/* human_choose_landing's busy-waits on SAMPLE_PLAYING once the astronef is down: the touchdown sound's, then the
 * step sound's (the original's re-reads of it) */
#define LANDING_TOUCHDOWN_WAIT_PC 0x16eaau
#define LANDING_STEP_WAIT_PC      0x16ed0u

static int land_or_mountain(uint8_t *image, int16_t col, int16_t row)
{
    int16_t class = (int16_t)terrain_class(image, deploy_map(image, MAP_CURRENT_PTR, col, row));
    return class == TERRAIN_LAND || class == TERRAIN_MOUNTAIN;
}

/* the astronef at (col, row) facing `orientation` has its three turrets' hexes (directions orientation, +2, +4) on
 * the board, in `zone`, off the board's rim (LANDING_COL_* / LANDING_ROW_*) and land or mountain. The direction is
 * the original's d4, which the caller's loop leaves there (include/regs.h): the shadow follows it. */
static int turrets_fit(uint8_t *image, int16_t col, int16_t row, int16_t orientation, uint8_t zone)
{
    int16_t dir;
    for (dir = orientation; dir < orientation + LANDING_TURRET_SPAN; dir += 2) {
        reg_word(&fmp_regs.d4, dir);
        if (!(uint16_t)hex_step_on_board(image, col, row, dir))
            return 0;
        int16_t turret_col = col, turret_row = row;
        hex_neighbour(image, &turret_col, &turret_row, dir);
        int16_t odd = turret_col & 1;
        if (deploy_map(image, LANDING_ZONE_MAP_PTR, turret_col, turret_row) != zone
            || turret_col < LANDING_COL_FIRST || turret_col > LANDING_COL_LAST
            || turret_row < LANDING_ROW_FIRST + odd || turret_row > LANDING_ROW_LAST + odd
            || !land_or_mountain(image, turret_col, turret_row))
            return 0;
    }
    reg_word(&fmp_regs.d4, dir);                 /* where the loop ends */
    return 1;
}

/* the astronef and its turrets (`turrets`: three unit-number words) set on the unit map around (col, row) */
static void place_astronef(uint8_t *image, int16_t astronef_no, uint32_t turrets, int16_t col, int16_t row, int16_t orientation)
{
    *board_cell(image, UNIT_MAP_PTR, col, row) = (uint8_t)astronef_no;
    uint32_t astronef = unit_record(image, astronef_no);
    image[astronef + UNIT_COL] = (uint8_t)col;
    image[astronef + UNIT_ROW] = (uint8_t)row;
    image[astronef + UNIT_FACING] = (uint8_t)orientation;
    for (int16_t turret = 0; turret < TURRETS_PER_ASTRONEF; turret++) {
        int16_t turret_col = col, turret_row = row;
        hex_neighbour(image, &turret_col, &turret_row, (int16_t)(orientation + 2 * turret));
        uint16_t turret_no = be16(image + turrets + 2u * (uint32_t)turret);
        *board_cell(image, UNIT_MAP_PTR, turret_col, turret_row) = (uint8_t)turret_no;
        uint32_t unit = unit_record(image, (int16_t)turret_no);
        image[unit + UNIT_COL] = (uint8_t)turret_col;
        image[unit + UNIT_ROW] = (uint8_t)turret_row;
    }
}

/* SAMPLE_PLAYING read at `site` until it is 0 (1) or a left click comes first (0); -1 when the kit's cap ran out */
static int landing_sound_ends(uint8_t *image, uint32_t site)
{
    for (;;) {
        uint16_t playing, pressed;
        if (!sched_poll16(image, SAMPLE_PLAYING, site, &playing))
            return -1;
        if (!playing)
            return 1;
        if (!select_poll(image, &pressed))
            return -1;
        if (pressed == SELECT_LEFT)
            return 0;
    }
}

/* $16ACE: a human player's landing site, chosen on the board: the overview first (VIEW_STATE_E set), then the
 * astronef descends (the looping sound, the view scrolled from (0, 0), the landing path) and follows the mouse as
 * its landing marker, a frame a pass, with the zones drawn while a right click fails. A left click turns it
 * (orientation 0 / 1, the low loop held a moment); a right click lands it on the hex under it when that hex is land or
 * mountain in a zone nobody took (landing_site_taken) and its turrets fit there (turrets_fit). Landed, it and its
 * turrets go on the unit map, the board is drawn once more, and the touchdown sound, then the step sound, are let
 * play out (a left click cuts either wait short). The zone landed in. Hotkeys and the edge scroll as on the board.
 * The original leaves its caller's d4 untouched up to the overview, which reads it uncleared (include/regs.h), and
 * the hotkeys' overview reads it too: the caller's at first, then what the loop leaves in it -- the turn's delay
 * count, a failed landing's turret direction. */
static int16_t choose_landing(uint8_t *image, int16_t astronef_no, uint32_t turrets);

int16_t human_choose_landing(uint8_t *image, int16_t astronef_no, uint32_t turrets)
{
    int16_t zone;
    KEEPING_REG(fmp_regs.d4, zone = choose_landing(image, astronef_no, turrets));   /* the original's movem */
    return zone;
}

static int16_t choose_landing(uint8_t *image, int16_t astronef_no, uint32_t turrets)
{
    build_zone_overlay(image);
    if (!select_released_polled(image))
        return 0;
    int16_t orientation = 0, placed = 0, zone = 0;
    set_mouse_hidden(image, 0);
    wr16(image + VIEW_STATE_E, 1);
    overview_screen(image);
    set_mouse_hidden(image, 1);
    sfx_12(image);
    scroll_view_to(image, 0, 0, (int16_t)be16(image + VIEW_COL), (int16_t)be16(image + VIEW_ROW));
    animate_path(image, 0, DEPLOY_PATH_Y, astronef_no, orientation, DEPLOY_PATH_XS, DEPLOY_PATH_YS, 1);
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), (int16_t)be16(image + VIEW_COL), (int16_t)be16(image + VIEW_ROW), 1);
    for (;;) {
        int16_t x = (int16_t)be16(image + MOUSE_X), y = (int16_t)be16(image + MOUSE_Y);
        int16_t redraw = (int16_t)handle_hotkeys(image);
        if (redraw)
            set_mouse_hidden(image, 1);
        wr16(image + SCROLL_ROWS, 0);
        wr16(image + SCROLL_COLS, 0);
        if (edge_scroll(image, x, y))
            redraw = 1;
        wr16(image + VIEW_ROW, (uint16_t)(be16(image + VIEW_ROW) + be16(image + SCROLL_ROWS)));
        wr16(image + VIEW_COL, (uint16_t)(be16(image + VIEW_COL) + be16(image + SCROLL_COLS)));
        uint16_t pressed;
        if (!select_poll(image, &pressed))
            return zone;
        if (pressed == SELECT_LEFT) {
            orientation ^= 1;
            stop_looping_sample(image);
            sfx_12_b(image);
            for (int16_t n = 0; n < LANDING_TURN_VSYNCS; n++)
                xbios_vsync(image);
            fmp_regs.d4 = LANDING_TURN_VSYNCS;   /* the count, in d4 from a moveq #0 */
            stop_looping_sample(image);
            sfx_12(image);
        }
        if (!select_poll(image, &pressed))
            return zone;
        int16_t hide_zones = 1;
        if (pressed == SELECT_RIGHT) {
            hide_zones = 0;
            int16_t col, row;
            hex_at_screen(image, (int16_t)(x + LANDING_HOT_SPOT), (int16_t)(y + LANDING_HOT_SPOT), (int16_t)be16(image + VIEW_COL), &col, &row);
            if (land_or_mountain(image, col, row)) {
                zone = deploy_map(image, LANDING_ZONE_MAP_PTR, col, row);
                if (!(uint16_t)landing_site_taken(image, zone) && turrets_fit(image, col, row, orientation, (uint8_t)zone)) {
                    stop_looping_sample(image);
                    sfx_12_short(image);
                    place_astronef(image, astronef_no, turrets, col, row, orientation);
                    placed = hide_zones = 1;
                }
            }
        }
        int16_t view_col = (int16_t)be16(image + VIEW_COL), view_row = (int16_t)be16(image + VIEW_ROW);
        draw_terrain(image, be32(image + MAP_CURRENT_PTR), view_col, view_row, redraw);
        if (!hide_zones)
            draw_zone_overlay(image, view_col, view_row);
        draw_board_units(image, view_col, view_row);
        if (placed) {
            swap_screens(image);
            copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
            if (landing_sound_ends(image, LANDING_TOUCHDOWN_WAIT_PC) == 1) {
                sfx_04(image);
                landing_sound_ends(image, LANDING_STEP_WAIT_PC);
            }
            return zone;
        }
        draw_landing_marker(image, x, y, orientation, astronef_no);
        swap_screens(image);
    }
}

/* $17246: a human player deploys its hold around the astronef, a frame a pass until the turn timer's event (set by
 * the timer, or by the look button when it ends with 1): the board with the zones drawn, the astronef's panel (its
 * hold list, scrolled) and the status panel; the carried unit drawn at the mouse. Panel buttons 0-3 take a list
 * entry (deploy_list_click), 5 / 6 scroll it, 7 drags the panel, 8 (or Esc) looks at the board; Tab and Return pick
 * rows 5 / 6 too. A board click picks a unit up (pick_up_at) or sets the carried one down (deploy_drop); Ctrl toggles
 * the free mode; a left click off the panel rotates a carried barge. At the end a carried unit goes back into the
 * hold. */
void human_deploy(uint8_t *image, int16_t player, int16_t zone)
{
    if (!select_released_polled(image))
        return;
    set_mouse_cursor_shape(image, CURSOR_SHAPE_CUSTOM, be32(image + DEPLOY_CURSOR));
    set_mouse_hidden(image, 0);
    uint32_t list = be32(image + (PLAYER_UNIT_LISTS + (uint32_t)((int32_t)player * 4)));
    int16_t astronef_no = (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)player * 2)));
    wr16(image + (PLAYER_HOLD_COUNTS + (uint32_t)((int32_t)player * 2)), (uint16_t)count_unit_list(image + list));
    int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, 1);
    draw_zone_overlay(image, col, row);
    draw_board_units(image, col, row);
    if (be16(image + STATUS_PANEL_SHOWN))
        draw_status_panel(image, (int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), 1);
    swap_screens(image);
    FRAME_ARRAY(panel, 4);                            /* the astronef panel's corner: x, then y (drag_unit_panel's refs) */
    wr16(image + panel, 0);
    wr16(image + panel + 2, 0);
    int16_t scroll = 0, shown = 0, carried = 0, free_mode = 0;
    translate_rect_table(0, 0, image + ASTRONEF_VIEW_BUTTONS, image + ASTRONEF_VIEW_LAYOUT);
    wr32(image + UNIT_PANEL_RECTS_PTR, ASTRONEF_VIEW_BUTTONS);
    wr32(image + ACTIVE_BUTTONS_PTR, ASTRONEF_VIEW_LAYOUT);
    wr16(image + STATUS_PANEL_SHOWN, 1);
    wr16(image + TIMER_EVENT, 0);
    for (;;) {
        int16_t x = (int16_t)(be16(image + MOUSE_X) + be16(image + BOARD_SCROLL_X));
        int16_t y = (int16_t)(be16(image + MOUSE_Y) + be16(image + BOARD_SCROLL_Y));
        int16_t redraw;
        CALL_WITH_REG_WORD(fmp_regs.d4, x, redraw = (int16_t)handle_hotkeys(image));   /* the original's x is in d4 */
        uint16_t polled;
        if (!select_poll(image, &polled))
            return;
        int16_t input = (int16_t)polled, dispatch = 0, act = 1;
        switch (image[LAST_KEY]) {
        case DEPLOY_KEY_FREE_MODE:
            free_mode ^= 1;
            if (!sched_wait8(image, LAST_KEY, 0, DEPLOY_CTRL_UP_WAIT_PC))
                return;
            break;
        case DEPLOY_KEY_SCROLL_DOWN: input = UNIT_BUTTON_SCROLL_DOWN, dispatch = 1; break;
        case DEPLOY_KEY_SCROLL_UP:   input = UNIT_BUTTON_SCROLL_UP, dispatch = 1; break;
        case DEPLOY_KEY_LOOK:        input = UNIT_BUTTON_CLOSE, dispatch = 1; break;
        }
        int16_t alternate = 0;
        if (!dispatch) {
            if (input == SELECT_LEFT && carried)
                input = SELECT_RIGHT, alternate = 1;
            if (input != SELECT_RIGHT)
                act = 0;
            else
                input = find_rect_at(image, x, y, ASTRONEF_VIEW_BUTTONS);
        }
        if (act) {
            if (input >= 0 && be16(image + STATUS_PANEL_SHOWN)) {
                if (input < HOLD_SLOT_BUTTONS)
                    carried = deploy_list_click(image, list, (int16_t)(scroll + input), carried, alternate, player);
                else if (input == UNIT_BUTTON_SCROLL_DOWN && scroll > 0)
                    scroll--;
                else if (input == UNIT_BUTTON_SCROLL_UP && scroll < HOLD_LIST_LAST)
                    scroll++;
                else if (input == UNIT_BUTTON_DRAG && !carried)
                    drag_unit_panel(image, astronef_no, panel, panel + 2, x, y, scroll);
                else if (input == UNIT_BUTTON_CLOSE) {
                    if (!input_released_polled(image))
                        return;
                    if (look_at_board(image))
                        wr16(image + TIMER_EVENT, 1);
                }
            } else if ((int16_t)polled == SELECT_LEFT) {
                if (carried)
                    rotate_barge(image, carried);
            } else {
                int16_t hex_col, hex_row;
                hex_at_screen(image, x, y, (int16_t)be16(image + VIEW_COL), &hex_col, &hex_row);
                carried = carried ? deploy_drop(image, carried, hex_col, hex_row, zone, free_mode)
                                  : pick_up_at(image, hex_col, hex_row, player);
            }
            if (!select_released_polled(image))
                return;
        }
        wr16(image + SCROLL_COLS, 0);
        wr16(image + SCROLL_ROWS, 0);
        redraw = (int16_t)(redraw + edge_scroll(image, x, y));
        wr16(image + VIEW_COL, (uint16_t)(be16(image + VIEW_COL) + be16(image + SCROLL_COLS)));
        wr16(image + VIEW_ROW, (uint16_t)(be16(image + VIEW_ROW) + be16(image + SCROLL_ROWS)));
        col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
        draw_terrain(image, be32(image + MAP_CURRENT_PTR), col, row, redraw);
        draw_zone_overlay(image, col, row);
        draw_board_units(image, col, row);
        if (be16(image + STATUS_PANEL_SHOWN)) {
            if (!be16(image + TIMER_EVENT))
                draw_astronef_panel(image, (int16_t)be16(image + panel), (int16_t)be16(image + panel + 2), unit_record(image, astronef_no), scroll);
            draw_status_panel(image, (int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), 1);
        }
        if (carried) {
            if (!shown)
                set_mouse_hidden(image, 1);
            draw_unit_icon(image, carried, (int16_t)(x - DEPLOY_ICON_OFFSET - be16(image + BOARD_SCROLL_X)),
                           (int16_t)(y - DEPLOY_ICON_OFFSET - be16(image + BOARD_SCROLL_Y)), be32(image + SCREEN_BACK_PTR));
        } else if (shown) {
            set_mouse_hidden(image, 0);
        }
        shown = carried;
        swap_screens(image);
        if (be16(image + TIMER_EVENT)) {
            wr16(image + TIMER_EVENT, 0);
            if (carried)
                build_unit(image, list, carried, str_length((const char *)(image + list)), player);
            return;
        }
    }
}
