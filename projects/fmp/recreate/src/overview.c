/* The overview: the whole board as a minimap with its legend and frame, native (batch 147). Its tables are pinned where
 * the original keeps them, its state words too (world_state.c for those the turn code shares). Verified on target by
 * atari/splice/test_splice.py (gen_batch27, 30, 31, 43 and others). */
#include <stddef.h>

#include "machine.h"
#include "misc.h"
#include "gfx.h"
#include "menu.h"
#include "players.h"
#include "panels.h"
#include "text.h"
#include "scores.h"
#include "crt0.h"
#include "sprites.h"
#include "cargo.h"
#include "hex.h"
#include "screen.h"
#include "cursor.h"
#include "ikbd.h"
#include "board_view.h"
#include "tos.h"
#include "sched.h"
#include "regs.h"
#include "fmp_at.h"

/* ---- the tables, the original's words (scripted from FULL.PRG) ---- */
FMP_AT(0x28f22) const int16_t minimap_shade_colours[MINIMAP_SHADES] = {9, 7, 14, 2, 3};
FMP_AT(0x290d0) const int16_t minimap_class_shades[TIDES * TERRAIN_CLASS_COUNT] = {
    0, 1, 2, 0, 1,    /* normal */
    0, 1, 2, 0, 0,    /* low */
    0, 1, 2, 1, 1,    /* high */
};
FMP_AT(0x29420) uint8_t small_font[SMALL_FONT_BYTES] = {
    0x00, 0x7c, 0x44, 0x44, 0x44, 0x7c, 0x00, 0x00,
    0x00, 0x7c, 0x7c, 0x7c, 0x7c, 0x7c, 0x00, 0x00,
    0x00, 0x44, 0x44, 0x38, 0x38, 0x10, 0x00, 0x00,
    0x00, 0x38, 0x7c, 0x7c, 0x7c, 0x38, 0x00, 0x00,
    0x00, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x00, 0x00,
    0x00, 0x38, 0x6c, 0x44, 0x6c, 0x38, 0x00, 0x00,
    0x00, 0x38, 0x44, 0x52, 0x5a, 0x52, 0x44, 0x38,
    0x00, 0x00, 0x7c, 0x00, 0x7c, 0x00, 0x00, 0x00,
    0x00, 0x38, 0x7c, 0x7c, 0x7c, 0x38, 0x00, 0x00,
    0x00, 0x00, 0x10, 0x10, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x38, 0x44, 0x44, 0x44, 0x38, 0x00, 0x00,
};
FMP_AT(0x29484) const int16_t minimap_slot_colours[MAX_PLAYERS + 1] = {0, 12, 11, 3, 1};
FMP_AT(0x2948e) const int16_t minimap_pontoon_colour = 12;
FMP_AT(0x29490) const uint16_t minimap_owner_bits[MINIMAP_OWNERS] = {0, 1, 2, 4, 8, 16};
FMP_AT(0x2949c) const uint16_t legend_kind_bits[LEGEND_KIND_ENTRIES] = {0, 1, 2, 4, 0x100, 0x10, 0x20, 0x40, 0x80, 0x100};
FMP_AT(0x294b0) const int16_t overview_legend_rects[OVERVIEW_LEGEND_ENTRIES][RECT_ENTRY_WORDS] = {
    {0, 176, 207, 64, 95},   {1, 208, 239, 64, 95},    {2, 240, 271, 64, 95},    {3, 272, 303, 64, 95},
    {12, 176, 207, 96, 127}, {13, 208, 239, 96, 127},  {16, 240, 271, 96, 127},  {18, 272, 303, 96, 127},
    {7, 176, 207, 128, 159}, {6, 208, 239, 128, 159},  {8, 240, 271, 128, 159},  {14, 272, 303, 128, 159},
    {11, 176, 239, 160, 191}, {10, 240, 271, 160, 191}, {15, 272, 303, 160, 191}, {19, 10, 151, 8, 193},
    {RECT_NONE, 0, 0, 0, 0},
};
FMP_AT(0x29756) const int16_t minimap_zone_colours[MINIMAP_ZONE_BITS + 1] = {7, 14, 4, 8, 8, 14, 14, 4, 4, 8, 8, 14, 4, 14, 4, 0};
FMP_AT(0x29ada) const int16_t legend_kind_x[LEGEND_KINDS] = {0, 211, 179, 243, 0, 243, 179, 179, 211};
FMP_AT(0x29aec) const int16_t legend_kind_y[LEGEND_KINDS] = {0, 128, 128, 128, 0, 160, 160, 96, 96};
FMP_AT(0x29afe) const int16_t frame_decor_x[FRAME_DECORS] = {176, 208, 240, 272, 176, 208, 240, 272, 176, 208, 240, 272, 176, 208, 240, 272};
FMP_AT(0x29b1e) const int16_t frame_decor_y[FRAME_DECORS] = {64, 64, 64, 64, 96, 96, 96, 96, 128, 128, 128, 128, 160, 160, 160, 160};
FMP_AT(0x29b3e) const int16_t frame_decor_sprite[FRAME_DECORS] = {0, 0, 0, 0, 0, 0, 1, 2, 0, 0, 0, 4, 0, 0, 0, 3};
FMP_AT(0x29b5e) const int16_t frame_kind_sprite[FRAME_DECORS] = {-1, -1, -1, -1, 54, 56, -1, -1, 14, 6, 22, -1, 0, -1, 38, -1};
FMP_AT(0x29b7e) const int16_t frame_piece_x[FRAME_PIECES] = {206, 0, 165, 0, 0, 91, 151, 0, 0, 70, 151};
FMP_AT(0x29b94) const int16_t frame_piece_y[FRAME_PIECES] = {189, 0, 195, 72, 7, 7, 71, 193, 199, 199, 193};

/* ---- the minimap's state ---- */
FMP_AT(0x2b1d0) int16_t minimap_tide;
FMP_AT(0x2b1d4) int16_t minimap_low_water;
FMP_AT(0x2b1d6) int16_t minimap_high_water;

/* $1B90E: normal tide 0/0, low 1/0, high 0/1; any other value leaves the two flags as they were */
void tide_colours(void)
{
    minimap_tide = tide;
    if (tide < 0 || tide > 2)
        return;
    minimap_low_water = tide == 1;
    minimap_high_water = tide == 2;
}

/* a LEGEND_MARK x LEGEND_MARK mark in LEGEND_MARK_COLOUR */
static void legend_mark(int16_t x, int16_t y)
{
    fill_rect(x, y, (int16_t)(x + LEGEND_MARK), (int16_t)(y + LEGEND_MARK), LEGEND_MARK_COLOUR);
}

/* $1B38E: with the small font in for the call, transparent text: each player's column -- its emblem and a
 * swatch per astronef it holds in their owners' colours --; a mark under each player selected in view_players
 * (a bit per player from bit 0), under each unit kind selected in view_kinds (legend_kind_bits, not the
 * turret), and by the ore and the two water entries when view_hex_marks, minimap_high_water and
 * minimap_low_water are set; the ink set and nothing written with it, as in the original */
void draw_overview_legend(void)
{
    uint8_t *font = text_font;
    text_font = small_font;
    text_opaque = 0;
    for (int16_t player = 0; player < num_players; player++) {
        int16_t x = (int16_t)(player * LEGEND_COLUMN + LEGEND_X);
        draw_sprite(player, x, LEGEND_EMBLEM_Y, screen_back, emblem_sprites);
        for (int16_t n = 0; n < player_astronefs_owned[player + 1]; n++) {
            int16_t y = (int16_t)(n * LEGEND_ASTRONEF_STEP + LEGEND_ASTRONEF_Y);
            int16_t colour = player_colours[owned_astronef_slots[player + 1][n]];
            fill_rect((int16_t)(x + LEGEND_SWATCH_DX0), y, (int16_t)(x + LEGEND_SWATCH_DX1), (int16_t)(y + LEGEND_SWATCH_ROWS), colour);
        }
    }
    int16_t selected = view_players;
    for (int16_t player = 0; player < num_players; player++, selected = (int16_t)(selected >> 1))
        if (selected & 1)
            legend_mark((int16_t)(player * LEGEND_COLUMN + LEGEND_X), LEGEND_PLAYER_MARK_Y);
    set_text_colours(LEGEND_INK, LEGEND_PAPER);
    for (int16_t kind = 1; kind < LEGEND_KINDS; kind++) {
        if (!(legend_kind_bits[kind] & (uint16_t)view_kinds) || kind == TURRET)
            continue;
        legend_mark(legend_kind_x[kind], (int16_t)(legend_kind_y[kind] + LEGEND_KIND_DY));
    }
    if (view_hex_marks)
        legend_mark(LEGEND_ORE_X, LEGEND_ORE_Y);
    if (minimap_high_water)
        legend_mark(LEGEND_WATER_X, LEGEND_WATER_Y1);
    if (minimap_low_water)
        legend_mark(LEGEND_WATER_X, LEGEND_WATER_Y2);
    text_font = font;
}

/* $1BE38: the overview's frame -- the minimap box, the legend side, the decorations and the frame pieces, the
 * unit kinds' icons (the ore's in slot FRAME_ORE_SLOT), the current player's name centred (gprintf "%s",
 * opaque), the action points and the turn number in digit sprites */
void draw_overview_frame(void)
{
    fill_rect(0, 0, FRAME_LEFT_X1, SCREEN_MAX_Y, FRAME_LEFT_COLOUR);
    fill_rect(MINIMAP_BOX_X0, MINIMAP_BOX_Y0, MINIMAP_BOX_X1, MINIMAP_BOX_Y1, MINIMAP_BOX_COLOUR);
    fill_rect(LEGEND_SIDE_X0, 0, SCREEN_MAX_X, SCREEN_MAX_Y, LEGEND_SIDE_COLOUR);
    for (int i = 0; i < FRAME_DECORS; i++)
        draw_sprite(frame_decor_sprite[i], frame_decor_x[i], frame_decor_y[i], screen_back, score_astronef_sprites);
    for (int i = 0; i < FRAME_PIECES; i++)
        draw_sprite_bottom((int16_t)i, frame_piece_x[i], frame_piece_y[i], screen_back, frame_piece_sprites);
    draw_sprite_bottom(FRAME_CORNER, FRAME_CORNER_X, FRAME_CORNER_Y, screen_back, frame_piece_sprites);
    for (int i = 0; i < FRAME_DECORS; i++) {
        int16_t kind = frame_kind_sprite[i], x = frame_decor_x[i], y = frame_decor_y[i];
        if (kind < 0)
            continue;
        if (i == FRAME_ORE_SLOT)
            draw_sprite(1, (int16_t)(x + FRAME_ORE_DXY), (int16_t)(y + FRAME_ORE_DXY), screen_back, icon_sprites);
        else
            draw_sprite(kind, x, (int16_t)(y + unit_sprite_dy[kind]), screen_back, unit_sprites);
    }
    draw_sprite(FRAME_LEGEND_TOP, LEGEND_SIDE_X0, 0, screen_back, score_astronef_sprites);
    text_opaque = (int16_t)TEXT_OPAQUE_ON;
    set_text_colours(FRAME_INK, FRAME_PAPER);
    const char *args[] = {player_names[current_player]};       /* gprintf's one argument, the name */
    int16_t x = (int16_t)(((int16_t)(FRAME_NAME_WIDTH - (int16_t)((int16_t)crt_strlen(args[0]) << CELL_SHIFT)) >> 1) + FRAME_NAME_X);
    gprintf(x, FRAME_NAME_Y, screen_back, FRAME_NAME_FORMAT, args);
    draw_action_points(FRAME_POINTS_X, FRAME_DIGITS_Y);
    draw_sprite((int16_t)(turn_number / 10), FRAME_TURN_X, FRAME_DIGITS_Y, screen_back, digit_sprites);
    draw_sprite((int16_t)(turn_number % 10), (int16_t)(FRAME_TURN_X + DIGIT_PIXELS), FRAME_DIGITS_Y, screen_back, digit_sprites);
}

/* a minimap hex: a 5 x 5 diamond -- a line, a 4 x 2 block, a line -- in its colour */
static void minimap_hex(int16_t x, int16_t y, int16_t colour)
{
    draw_hline((int16_t)(x + 2), (int16_t)(y + 1), (int16_t)(x + 4), colour);
    fill_rect((int16_t)(x + 1), (int16_t)(y + 2), (int16_t)(x + 5), (int16_t)(y + 4), colour);
    draw_hline((int16_t)(x + 2), (int16_t)(y + 5), (int16_t)(x + 4), colour);
}

/* $1B5D0: the board in the overview's box (the horizontal clip set to it, the small font in, both put back):
 * a first pass draws every hex in its terrain's colour at minimap_tide (or its landing zone's when
 * minimap_show_zones), with a '*' where view_hex_marks asks for the selected players' hexes (view_players' bits
 * in hex_flags); a second pass marks the units, ore and pontoons the selections show (owner's bit in
 * view_players, kind bit in minimap_kinds) with their characters. An even column shows 23 hexes, an odd one 24,
 * the maps walked as the original walks them (hex_flags only while view_hex_marks is set). A tide past 2 would leave
 * the original's map pointer as its caller had the register: the C refuses to guess and takes the normal map; its
 * shades are read from minimap_class_shades at that tide's row all the same, as the original's. */
void draw_minimap(void)
{
    const uint16_t *flags = hex_flags;
    const uint8_t *pontoons = pontoon_map, *zones = landing_zone_map;
    uint8_t *font = text_font;
    int16_t clip_x0 = clip_x_min, clip_x1 = clip_x_max;
    clip_x_min = MINIMAP_CLIP_X0;
    clip_x_max = MINIMAP_CLIP_X1;
    text_font = small_font;
    text_opaque = 0;
    const uint8_t *terrain = minimap_tide == 1 ? map_low : minimap_tide == 2 ? map_high : map_normal;
    const int16_t *shades = minimap_class_shades + minimap_tide * TERRAIN_CLASS_COUNT;
    uint16_t selected = (uint16_t)(((uint16_t)view_players << MINIMAP_PLAYER_SHIFT) & MINIMAP_PLAYER_BITS);
    int16_t y = MINIMAP_TOP;
    for (int16_t col = 0; col < BOARD_COLS; col++, y = (int16_t)(y + MINIMAP_COLUMN_STEP)) {
        int16_t count = BOARD_ROWS - 1, x = MINIMAP_EVEN_X;
        if (col & 1) {
            terrain++, flags++, zones++;
            count = BOARD_ROWS, x = MINIMAP_ODD_X;
        }
        for (int16_t n = 0; n < count; n++, x = (int16_t)(x + MINIMAP_HEX_STEP)) {
            int16_t colour;
            if (minimap_show_zones)
                colour = minimap_zone_colours[*zones++ & MINIMAP_ZONE_BITS];
            else
                colour = minimap_shade_colours[shades[(int16_t)terrain_class(*terrain++)]];
            minimap_hex(x, y, colour);
            if (!view_hex_marks)
                continue;
            if (*flags++ & selected & MINIMAP_PLAYER_BITS) {
                set_text_colours(MINIMAP_MARK_INK, 0);
                draw_char_at(x, y, screen_back, MINIMAP_MARK);
            }
        }
    }
    const uint8_t *units = unit_map;
    uint16_t kind = 0, players = 0;
    int16_t colour = 0, ch = 0;
    y = MINIMAP_TOP;
    for (int16_t col = 0; col < BOARD_COLS; col++, y = (int16_t)(y + MINIMAP_COLUMN_STEP)) {
        int16_t count = BOARD_ROWS - 1, x = MINIMAP_EVEN_X;
        if (col & 1) {
            units++, pontoons++;
            count = BOARD_ROWS, x = MINIMAP_ODD_X;
        }
        for (int16_t n = 0; n < count; n++, x = (int16_t)(x + MINIMAP_HEX_STEP), pontoons++) {
            uint8_t item = *units++;
            kind = item;                                  /* an empty hex leaves 0 here: it shows nothing */
            if (item >= ORE_FIRST) {
                colour = MINIMAP_ORE_COLOUR, kind = MINIMAP_ORE_KIND, players = MINIMAP_ALL_PLAYERS, ch = MINIMAP_ORE_CHAR;
            } else if (item) {
                const uint8_t *unit = unit_record_at(item);
                uint8_t type = unit[UNIT_TYPE];
                kind = legend_kind_bits[type];
                players = minimap_owner_bits[unit[UNIT_OWNER]];
                colour = minimap_slot_colours[unit[UNIT_SLOT]];
                ch = (int16_t)(type - 1);
                if (type == TURRET && (unit[UNIT_FLAGS] & FLAG_DESTROYED))
                    ch = MINIMAP_WRECK_CHAR;
            } else if (*pontoons) {
                kind = legend_kind_bits[PONTOON], players = MINIMAP_ALL_PLAYERS;
                colour = minimap_pontoon_colour, ch = MINIMAP_PONTOON_CHAR;
            }
            if ((players & (uint16_t)view_players) && (kind & (uint16_t)minimap_kinds)) {
                set_text_colours(colour, 0);
                draw_char_at(x, y, screen_back, (int16_t)(ch + MINIMAP_CHAR_BASE));
            }
        }
    }
    text_font = font;
    clip_x_max = clip_x1;
    clip_x_min = clip_x0;
}

/* $1B590: when `redraw`, the overview built in pak_screen_buffer (the back screen pointed there for the frame, the
 * legend and the minimap, then put back); then the buffer copied to the back screen */
void draw_overview(int16_t redraw)
{
    if (redraw) {
        uint8_t *back = screen_back;
        screen_back = pak_screen_buffer;
        draw_overview_frame();
        draw_overview_legend();
        draw_minimap();
        screen_back = back;
    }
    copy_32000_bytes(pak_screen_buffer, screen_back);
}

/* $1ECA4: while the computer plays, the overview instead of the board (the tide's colours, drawn afresh), the
 * screens swapped, and the three movement classes' graph neighbour slots carved out of the new back screen */
void computer_view_update(void)
{
    computer_view_shown = 0;
    view_hex_marks = 0;
    tide_colours();
    draw_overview(1);
    swap_screens();
    carve_graph_slots(ai_graph_neighbours, screen_back);
    computer_view_shown = 1;
}

/* the three movement classes' neighbour-slot pointers, AI_GRAPH_SLOTS_BYTES apart from `slots` (the original's inline
 * code at $1ECC8 in computer_view_update and at $1EDFE in computer_turn) */
void carve_graph_slots(uint8_t **pointers, uint8_t *slots)
{
    for (int class = 0; class < AI_MOVE_CLASSES; class++, slots += AI_GRAPH_SLOTS_BYTES)
        pointers[class] = slots;
}

/* the minimap's kind mask: every kind when view_all_kinds says all, else view_kinds' with the two always shown */
static void overview_kinds(void)
{
    minimap_kinds = (int16_t)(view_all_kinds ? OVERVIEW_ALL_KINDS : (uint16_t)view_kinds | OVERVIEW_FIXED_KINDS);
}

/* poll_select_input until nothing is down, each poll a scheduled-write wait's iteration (wait_select_released's
 * loop, as overview_screen's polls are all counted); 0 once the kit's cap is spent */
static int overview_released(void)
{
    uint16_t pressed;
    do
        if (!select_poll(&pressed))
            return 0;
    while (pressed);
    return 1;
}

/* overview_screen's choices: a hotkey or a left click on the legend picks one, a right click on the legend
 * previews one of the first kinds while held */
enum overview_choice { OV_PLAYER_1, OV_PLAYER_2, OV_PLAYER_3, OV_PLAYER_4, OV_ALL_KINDS, OV_KIND_FIRST = 6, OV_KIND_7, OV_KIND_8,
                       OV_KIND_9, OV_KIND_10, OV_KIND_11, OV_KIND_12, OV_KIND_LAST, OV_HIGH_WATER, OV_LOW_WATER, OV_ZONES,
                       OV_LEAVE = 18, OV_MINIMAP_CLICK, OV_CHOICES };

/* the hotkeys (Atari scancodes): keypad - and +, then keypad 7 8 9 4 5 6 1 2 3 0 . */
static const struct { uint8_t key; uint8_t choice; } overview_keys[] = {
    {SCANCODE_ESC, OV_LEAVE}, {0x4a, OV_PLAYER_4}, {0x4e, OV_LEAVE}, {0x67, OV_PLAYER_1}, {0x68, OV_PLAYER_2}, {0x69, OV_PLAYER_3},
    {0x6a, OV_KIND_12}, {0x6b, OV_KIND_LAST}, {0x6c, OV_ZONES}, {0x6d, OV_KIND_7}, {0x6e, OV_KIND_FIRST}, {0x6f, OV_KIND_8},
    {0x70, OV_KIND_11}, {0x71, OV_KIND_10},
};

/* the tide the minimap shows, cycled by OVERVIEW_TIDE_KEY: normal -> high water -> low water -> normal */
static void cycle_minimap_tide(void)
{
    switch (minimap_tide) {
    case 0:
        minimap_tide = 2, minimap_high_water = 1, minimap_low_water = 0;
        break;
    case 1:
        minimap_tide = 0, minimap_high_water = 0, minimap_low_water = 0;
        break;
    case 2:
        minimap_tide = 1, minimap_high_water = 0, minimap_low_water = 1;
        break;
    }
}

/* one choice (a hotkey's or a left click's on the legend); 1 when the overview must be redrawn, else `redraw` */
static int16_t overview_choose(int16_t choice, int16_t x, int16_t y, int16_t redraw, int16_t *running)
{
    if (choice >= OV_PLAYER_1 && choice <= OV_PLAYER_4) {
        view_players ^= (int16_t)(1 << choice);       /* the original's eor.b on the word's low byte */
        return 1;
    }
    if (choice >= OV_KIND_FIRST && choice <= OV_KIND_LAST) {
        view_kinds ^= (int16_t)legend_kind_bits[choice - OV_KIND_BASE];
        return 1;
    }
    switch (choice) {
    case OV_ALL_KINDS:
        view_all_kinds ^= 1;
        return 1;
    case OV_HIGH_WATER:                          /* high water on or off, unless low water is on */
        if (minimap_low_water)
            return redraw;
        minimap_high_water ^= 1;
        minimap_tide = minimap_high_water ? 2 : 0;
        return 1;
    case OV_LOW_WATER:
        if (minimap_high_water)
            return redraw;
        minimap_low_water ^= 1;
        minimap_tide = minimap_low_water ? 1 : 0;
        return 1;
    case OV_ZONES:
        view_hex_marks ^= 1;
        return 1;
    case OV_LEAVE:
        *running = 0;
        overview_released();
        return redraw;
    case OV_MINIMAP_CLICK:
        minimap_click_to_view(x, y);
        return 1;
    }
    return redraw;
}

/* a right click on the legend: a kind's (or the zones') minimap shown as a preview while the button is held */
static void overview_preview(int16_t choice)
{
    int16_t kinds = minimap_kinds, zones = view_hex_marks;
    if (choice == OV_ZONES)
        view_hex_marks ^= 1;
    else
        minimap_kinds = (int16_t)(kinds ^ legend_kind_bits[choice - OV_KIND_BASE]);
    set_mouse_hidden(1);
    copy_32000_bytes(screen_front, screen_back);
    draw_minimap();
    minimap_kinds = kinds;                       /* (the zones path restores a stale word the original never set: the loop's
                                                  * tail recomputes minimap_kinds before anything reads it) */
    uint16_t pressed;
    do {
        swap_screens();
        for (int vbl = 0; vbl < PREVIEW_VBLS; vbl++)
            xbios_vsync();
        if (!select_poll(&pressed))
            return;
    } while (pressed);
    set_mouse_hidden(0);
    view_hex_marks = zones;
}

/* $1B952: the overview -- the whole board as a minimap with its legend, the board's view framed on it -- until Esc,
 * the legend's leave button or the turn timer: hotkeys and left clicks on the legend pick the players, kinds,
 * tide and zones shown (or, on the minimap, move the view there), right clicks preview while held. Then the
 * cursor, scroll and panel buttons are put back and the view follows the frame. Every poll of poll_select_input
 * and the hotkey's release go through the kit's scheduled-write model. In the pinned builds the first pass's redraw
 * flag is the original's d4, which it never clears first: whatever its caller left there (include/regs.h); nonzero,
 * the first pass draws the overview in full again and waits for a release. The release starts it clear (STATUS.md,
 * "Known bugs fixed", 19). */
void overview_screen(void)
{
    const uint16_t *cursor = set_mouse_cursor_shape(CURSOR_SHAPE_KEEP, NULL);
    set_mouse_cursor_shape(OVERVIEW_CURSOR_SHAPE, NULL);
    int16_t scroll_x = board_scroll_x, scroll_y = board_scroll_y;
    board_scroll_y = 0;
    board_scroll_x = 0;
    int16_t buttons = panel_buttons_enabled;
    panel_buttons_enabled = 0;
    overview_kinds();
    tide_colours();
    minimap_frame_x = (int16_t)(view_row * MINIMAP_COL_PIXELS + MINIMAP_LEFT_EVEN);
    if (view_col & 1)
        minimap_frame_x = (int16_t)(minimap_frame_x - (MINIMAP_LEFT_EVEN - MINIMAP_LEFT_ODD));
    minimap_frame_y = (int16_t)(view_col * MINIMAP_ROW_PIXELS + MINIMAP_TOP);
    minimap_frame_w = OVERVIEW_FRAME_W;
    minimap_frame_h = OVERVIEW_FRAME_H;
    draw_overview(1);
    swap_screens();
    copy_32000_bytes(screen_front, screen_back);
#ifdef FMP_PINNED
    int16_t running = 1, redraw = reg_low(fmp_regs.d4), x = 0, y = 0;
#else
    /* a fix (STATUS.md, "Known bugs fixed", 19): the original's first pass took whatever d4 held as its redraw flag --
     * a second full draw and a wait for a release, from the second player on; the release starts it clear (the
     * overview was just drawn in full above) */
    int16_t running = 1, redraw = 0, x = 0, y = 0;
#endif
    while (running) {
        int16_t choice = -1;
        for (unsigned k = 0; k < sizeof overview_keys / sizeof overview_keys[0]; k++)
            if (last_key == overview_keys[k].key)
                choice = overview_keys[k].choice;
        if (choice >= 0) {
            redraw = overview_choose(choice, x, y, redraw, &running);
        } else {
            if (last_key == OVERVIEW_TIDE_KEY) {
                cycle_minimap_tide();
                if (!sched_wait8(LOW_MEMORY, ADDRESS_OF(&last_key), 0, TIDE_KEY_UP_WAIT_PC))
                    return;
                redraw = 1;
            }
            uint16_t pressed;
            if (!select_poll(&pressed))
                return;
            if (pressed == SELECT_LEFT) {
                x = mouse_x, y = mouse_y;
                choice = find_rect_at(x, y, overview_legend_rects[0]);
                if (choice >= 0 && choice < OV_CHOICES)
                    redraw = overview_choose(choice, x, y, redraw, &running);
            } else {
                if (!select_poll(&pressed))
                    return;
                if (pressed == SELECT_RIGHT) {
                    x = mouse_x, y = mouse_y;
                    choice = find_rect_at(x, y, overview_legend_rects[0]);
                    if ((choice >= OV_KIND_FIRST && choice <= OV_KIND_LAST) || choice == OV_ZONES) {
                        overview_preview(choice);
                        redraw = 1;
                    }
                }
            }
        }
        overview_kinds();
        if (last_key == SCANCODE_ESC)
            running = 0;
        draw_overview(redraw);
        text_opaque = (int16_t)TEXT_OPAQUE_ON;
        set_text_colours(OVERVIEW_TIMER_INK, OVERVIEW_TIMER_PAPER);
        draw_timer(OVERVIEW_TIMER_X, OVERVIEW_TIMER_Y);
        draw_rect(minimap_frame_x, minimap_frame_y, (int16_t)(minimap_frame_x + minimap_frame_w), (int16_t)(minimap_frame_y + minimap_frame_h),
                  OVERVIEW_FRAME_COLOUR);
        swap_screens();
        if (redraw) {
            redraw = 0;
            if (!overview_released())
                return;
        }
        if (timer_event)
            running = 0;
    }
    panel_buttons_enabled = buttons;
    set_mouse_cursor_shape(CURSOR_SHAPE_CUSTOM, cursor);
    board_scroll_x = scroll_x;
    board_scroll_y = scroll_y;
    view_col = (int16_t)((int16_t)(minimap_frame_y - MINIMAP_TOP) / MINIMAP_ROW_PIXELS);
    /* the parity offsets the other way round from the frame's (an odd column's row from 10, not 7), as the original */
    int16_t left = (view_col & 1) ? MINIMAP_LEFT_EVEN : MINIMAP_LEFT_ODD;
    view_row = (int16_t)((int16_t)(minimap_frame_x - left) / MINIMAP_COL_PIXELS);
}
