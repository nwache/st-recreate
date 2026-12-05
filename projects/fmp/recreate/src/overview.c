/* overview module helpers, verified against the original by test/test_catalog.py (gen_misc.py). */
#include "machine.h"
#include "misc.h"
#include "gfx.h"
#include "menu.h"
#include "players.h"
#include "panels.h"
#include "text.h"
#include "scores.h"
#include "crt0.h"
#include "frame.h"
#include "sprites.h"
#include "cargo.h"
#include "hex.h"
#include "screen.h"
#include "cursor.h"
#include "board_view.h"
#include "tos.h"
#include "sched.h"
#include "regs.h"

/* $1B90E: normal tide 0/0, low 1/0, high 0/1; any other value leaves the two flags as they were */
void tide_colours(uint8_t *image)
{
    int16_t tide = (int16_t)be16(image + TIDE);
    wr16(image + MINIMAP_TIDE, (uint16_t)tide);
    if (tide < 0 || tide > 2)
        return;
    wr16(image + MINIMAP_LOW_WATER, tide == 1);
    wr16(image + MINIMAP_HIGH_WATER, tide == 2);
}

/* a LEGEND_MARK x LEGEND_MARK mark in LEGEND_MARK_COLOUR */
static void legend_mark(uint8_t *image, int16_t x, int16_t y)
{
    fill_rect(image, x, y, (int16_t)(x + LEGEND_MARK), (int16_t)(y + LEGEND_MARK), LEGEND_MARK_COLOUR);
}

/* $1B38E: with the small font in for the call, transparent text: each player's column -- its emblem and a
 * swatch per astronef it holds in their owners' colours --; a mark under each player selected in VIEW_STATE_F
 * (a bit per player from bit 0), under each unit kind selected in VIEW_STATE_B (LEGEND_KIND_BITS, not the
 * turret), and by the ore and the two water entries when VIEW_STATE_D, MINIMAP_HIGH_WATER and
 * MINIMAP_LOW_WATER are set; the ink set and nothing written with it, as in the original */
void draw_overview_legend(uint8_t *image)
{
    uint32_t font = be32(image + TEXT_FONT_PTR);
    wr32(image + TEXT_FONT_PTR, SMALL_FONT);
    wr16(image + TEXT_OPAQUE, 0);
    for (int16_t player = 0; player < (int16_t)be16(image + NUM_PLAYERS); player++) {
        int16_t x = (int16_t)(player * LEGEND_COLUMN + LEGEND_X);
        draw_back_sprite(image, player, x, LEGEND_EMBLEM_Y, EMBLEM_SPRITES);
        for (int16_t n = 0; n < (int16_t)be16(image + ASTRONEFS_OWNED + 2u * (uint32_t)(player + 1)); n++) {
            int16_t y = (int16_t)(n * LEGEND_ASTRONEF_STEP + LEGEND_ASTRONEF_Y);
            uint32_t slot = OWNED_ASTRONEF_SLOTS + (uint32_t)((int32_t)(int16_t)(player + 1) * OWNED_SLOTS_STRIDE + n * 2);
            int16_t colour = (int16_t)be16(image + (PLAYER_COLOURS + (uint32_t)((int32_t)(int16_t)be16(image + slot) * 2)));
            fill_rect(image, (int16_t)(x + LEGEND_SWATCH_DX0), y, (int16_t)(x + LEGEND_SWATCH_DX1), (int16_t)(y + LEGEND_SWATCH_ROWS), colour);
        }
    }
    int16_t selected = (int16_t)be16(image + VIEW_STATE_F), kinds = (int16_t)be16(image + VIEW_STATE_B);
    for (int16_t player = 0; player < (int16_t)be16(image + NUM_PLAYERS); player++, selected = (int16_t)(selected >> 1))
        if (selected & 1)
            legend_mark(image, (int16_t)(player * LEGEND_COLUMN + LEGEND_X), LEGEND_PLAYER_MARK_Y);
    set_text_colours(image, LEGEND_INK, LEGEND_PAPER);
    for (int16_t kind = 1; kind < LEGEND_KINDS; kind++) {
        uint32_t word = 2u * (uint32_t)kind;
        if (!(be16(image + LEGEND_KIND_BITS + word) & (uint16_t)kinds) || kind == TURRET)
            continue;
        int16_t x = (int16_t)be16(image + LEGEND_KIND_X + word), y = (int16_t)be16(image + LEGEND_KIND_Y + word);
        legend_mark(image, x, (int16_t)(y + LEGEND_KIND_DY));
    }
    if (be16(image + VIEW_STATE_D))
        legend_mark(image, LEGEND_ORE_X, LEGEND_ORE_Y);
    if (be16(image + MINIMAP_HIGH_WATER))
        legend_mark(image, LEGEND_WATER_X, LEGEND_WATER_Y1);
    if (be16(image + MINIMAP_LOW_WATER))
        legend_mark(image, LEGEND_WATER_X, LEGEND_WATER_Y2);
    wr32(image + TEXT_FONT_PTR, font);
}

/* $1BE38: the overview's frame -- the minimap box, the legend side, the decorations and the frame pieces, the
 * unit kinds' icons (the ore's in slot FRAME_ORE_SLOT), the current player's name centred (gprintf "%s",
 * opaque), the action points and the turn number in digit sprites */
void draw_overview_frame(uint8_t *image)
{
    FRAME_ARRAY(args, GPRINTF_LONG_ARG);
    fill_rect(image, 0, 0, FRAME_LEFT_X1, SCREEN_MAX_Y, FRAME_LEFT_COLOUR);
    fill_rect(image, MINIMAP_BOX_X0, MINIMAP_BOX_Y0, MINIMAP_BOX_X1, MINIMAP_BOX_Y1, MINIMAP_BOX_COLOUR);
    fill_rect(image, LEGEND_SIDE_X0, 0, SCREEN_MAX_X, SCREEN_MAX_Y, LEGEND_SIDE_COLOUR);
    for (uint32_t i = 0; i < FRAME_DECORS; i++)
        draw_back_sprite(image, (int16_t)be16(image + FRAME_DECOR_SPRITE + 2 * i), (int16_t)be16(image + FRAME_DECOR_X + 2 * i),
                         (int16_t)be16(image + FRAME_DECOR_Y + 2 * i), SCORE_ASTRONEF_SPRITES);
    uint32_t screen = be32(image + SCREEN_BACK_PTR);
    for (uint32_t i = 0; i < FRAME_PIECES; i++)
        draw_sprite_bottom(image, (int16_t)i, (int16_t)be16(image + FRAME_PIECE_X + 2 * i), (int16_t)be16(image + FRAME_PIECE_Y + 2 * i),
                           screen, be32(image + FRAME_PIECE_SPRITES));
    draw_sprite_bottom(image, FRAME_CORNER, FRAME_CORNER_X, FRAME_CORNER_Y, screen, be32(image + FRAME_PIECE_SPRITES));
    for (uint32_t i = 0; i < FRAME_DECORS; i++) {
        int16_t kind = (int16_t)be16(image + FRAME_KIND_SPRITE + 2 * i);
        int16_t x = (int16_t)be16(image + FRAME_DECOR_X + 2 * i), y = (int16_t)be16(image + FRAME_DECOR_Y + 2 * i);
        if (kind < 0)
            continue;
        if (i == FRAME_ORE_SLOT)
            draw_back_sprite(image, 1, (int16_t)(x + FRAME_ORE_DXY), (int16_t)(y + FRAME_ORE_DXY), SPRITE_BANK_2B110);
        else
            draw_back_sprite(image, kind, x, (int16_t)(y + (int16_t)be16(image + (UNIT_SPRITE_DY + (uint32_t)((int32_t)kind * 2)))),
                             UNIT_SPRITES);
    }
    draw_back_sprite(image, FRAME_LEGEND_TOP, LEGEND_SIDE_X0, 0, SCORE_ASTRONEF_SPRITES);
    wr16(image + TEXT_OPAQUE, TEXT_OPAQUE_ON);
    set_text_colours(image, FRAME_INK, FRAME_PAPER);
    uint32_t name = PLAYER_NAMES + (uint32_t)((int32_t)(int16_t)be16(image + CURRENT_PLAYER) << PLAYER_NAME_SHIFT);
    int16_t x = (int16_t)(((int16_t)(FRAME_NAME_WIDTH - (int16_t)((int16_t)crt_strlen(image, name) << CELL_SHIFT)) >> 1) + FRAME_NAME_X);
    wr32(image + args, name);
    gprintf(image, x, FRAME_NAME_Y, be32(image + SCREEN_BACK_PTR), FRAME_NAME_FORMAT, args);
    draw_action_points(image, FRAME_POINTS_X, FRAME_DIGITS_Y);
    int16_t turn = (int16_t)be16(image + TURN_NUMBER);
    draw_back_sprite(image, (int16_t)(turn / 10), FRAME_TURN_X, FRAME_DIGITS_Y, DIGIT_SPRITES);
    draw_back_sprite(image, (int16_t)(turn % 10), (int16_t)(FRAME_TURN_X + DIGIT_PIXELS), FRAME_DIGITS_Y, DIGIT_SPRITES);
}

/* a minimap hex: a 5 x 5 diamond -- a line, a 4 x 2 block, a line -- in its colour */
static void minimap_hex(uint8_t *image, int16_t x, int16_t y, int16_t colour)
{
    draw_hline(image, (int16_t)(x + 2), (int16_t)(y + 1), (int16_t)(x + 4), colour);
    fill_rect(image, (int16_t)(x + 1), (int16_t)(y + 2), (int16_t)(x + 5), (int16_t)(y + 4), colour);
    draw_hline(image, (int16_t)(x + 2), (int16_t)(y + 5), (int16_t)(x + 4), colour);
}

/* $1B5D0: the board in the overview's box (the horizontal clip set to it, the small font in, both put back):
 * a first pass draws every hex in its terrain's colour at MINIMAP_TIDE (or its landing zone's when
 * MINIMAP_SHOW_ZONES), with a '*' where VIEW_STATE_D asks for the selected players' hexes (VIEW_STATE_F's bits
 * in hex_flags); a second pass marks the units, ore and pontoons the selections show (owner's bit in
 * VIEW_STATE_F, kind bit in VIEW_STATE_C) with their characters. An even column shows 23 hexes, an odd one 24,
 * the maps walked byte by byte as the original walks them (hex_flags only while VIEW_STATE_D is set). A tide
 * past 2 would leave the original's map pointer as its caller had the register: the C refuses to guess and
 * takes the normal map. */
void draw_minimap(uint8_t *image)
{
    uint32_t flags = be32(image + HEX_FLAGS_PTR), pontoons = be32(image + PONTOON_MAP_PTR);
    uint32_t zones = be32(image + LANDING_ZONE_MAP_PTR), font = be32(image + TEXT_FONT_PTR);
    uint16_t clip_x0 = be16(image + CLIP_X_MIN), clip_x1 = be16(image + CLIP_X_MAX);
    wr16(image + CLIP_X_MIN, MINIMAP_CLIP_X0);
    wr16(image + CLIP_X_MAX, MINIMAP_CLIP_X1);
    wr32(image + TEXT_FONT_PTR, SMALL_FONT);
    wr16(image + TEXT_OPAQUE, 0);
    int16_t tide = (int16_t)be16(image + MINIMAP_TIDE);
    uint32_t terrain = be32(image + (tide == 1 ? MAP_LOW_PTR : tide == 2 ? MAP_HIGH_PTR : MAP_NORMAL_PTR));
    uint16_t selected = (uint16_t)((be16(image + VIEW_STATE_F) << MINIMAP_PLAYER_SHIFT) & MINIMAP_PLAYER_BITS);
    int16_t y = MINIMAP_TOP;
    for (int16_t col = 0; col < BOARD_COLS; col++, y = (int16_t)(y + MINIMAP_COLUMN_STEP)) {
        int16_t count = BOARD_ROWS - 1, x = MINIMAP_EVEN_X;
        if (col & 1) {
            terrain++, flags += HEX_FLAG_BYTES, zones++;
            count = BOARD_ROWS, x = MINIMAP_ODD_X;
        }
        for (int16_t n = 0; n < count; n++, x = (int16_t)(x + MINIMAP_HEX_STEP)) {
            int16_t colour;
            if (be16(image + MINIMAP_SHOW_ZONES)) {
                colour = (int16_t)be16(image + MINIMAP_ZONE_COLOURS + 2u * (image[zones++] & MINIMAP_ZONE_BITS));
            } else {
                int16_t class = (int16_t)terrain_class(image, image[terrain++]);
                uint32_t shade = MINIMAP_CLASS_SHADES + (uint32_t)((int32_t)tide * MINIMAP_SHADES_PER_TIDE + (int32_t)class * 2);
                colour = (int16_t)be16(image + (MINIMAP_SHADE_COLOURS + (uint32_t)((int32_t)(int16_t)be16(image + shade) * 2)));
            }
            minimap_hex(image, x, y, colour);
            if (!be16(image + VIEW_STATE_D))
                continue;
            uint16_t hex_flags = be16(image + flags);
            flags += HEX_FLAG_BYTES;
            if (hex_flags & selected & MINIMAP_PLAYER_BITS) {
                set_text_colours(image, MINIMAP_MARK_INK, 0);
                draw_char_at(image, x, y, be32(image + SCREEN_BACK_PTR), MINIMAP_MARK);
            }
        }
    }
    uint32_t units = be32(image + UNIT_MAP_PTR);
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
            uint8_t item = image[units++];
            kind = item;                                  /* an empty hex leaves 0 here: it shows nothing */
            if (item >= ORE_FIRST) {
                colour = MINIMAP_ORE_COLOUR, kind = MINIMAP_ORE_KIND, players = MINIMAP_ALL_PLAYERS, ch = MINIMAP_ORE_CHAR;
            } else if (item) {
                uint32_t unit = be32(image + UNIT_TABLE_PTR) + ((uint32_t)item << UNIT_RECORD_SHIFT);
                uint8_t type = image[unit + UNIT_TYPE];
                kind = be16(image + LEGEND_KIND_BITS + 2u * type);
                players = be16(image + MINIMAP_PLAYER_BITS_OF + 2u * image[unit + UNIT_OWNER]);
                colour = (int16_t)be16(image + MINIMAP_SLOT_COLOURS + 2u * image[unit + UNIT_SLOT]);
                ch = (int16_t)(type - 1);
                if (type == TURRET && (image[unit + UNIT_FLAGS] & FLAG_DESTROYED))
                    ch = MINIMAP_WRECK_CHAR;
            } else if (image[pontoons]) {
                kind = be16(image + MINIMAP_PONTOON_KIND), players = MINIMAP_ALL_PLAYERS;
                colour = (int16_t)be16(image + MINIMAP_PONTOON_COLOUR), ch = MINIMAP_PONTOON_CHAR;
            }
            if ((players & be16(image + VIEW_STATE_F)) && (kind & be16(image + VIEW_STATE_C))) {
                set_text_colours(image, colour, 0);
                draw_char_at(image, x, y, be32(image + SCREEN_BACK_PTR), (int16_t)(ch + MINIMAP_CHAR_BASE));
            }
        }
    }
    wr32(image + TEXT_FONT_PTR, font);
    wr16(image + CLIP_X_MAX, clip_x1);
    wr16(image + CLIP_X_MIN, clip_x0);
}

/* $1B590: when `redraw`, the overview built in PAK_SCREEN_BUFFER (the back screen pointed there for the
 * frame, the legend and the minimap, then put back); then the buffer copied to the back screen */
void draw_overview(uint8_t *image, int16_t redraw)
{
    if (redraw) {
        uint32_t back = be32(image + SCREEN_BACK_PTR);
        wr32(image + SCREEN_BACK_PTR, be32(image + PAK_SCREEN_BUFFER));
        draw_overview_frame(image);
        draw_overview_legend(image);
        draw_minimap(image);
        wr32(image + SCREEN_BACK_PTR, back);
    }
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
}

/* $1ECA4: while the computer plays, the overview instead of the board (the tide's colours, drawn afresh), the
 * screens swapped, and the three movement classes' graph neighbour slots carved out of the new back screen */
void computer_view_update(uint8_t *image)
{
    wr16(image + COMPUTER_VIEW_SHOWN, 0);
    wr16(image + VIEW_STATE_D, 0);
    tide_colours(image);
    draw_overview(image, 1);
    swap_screens(image);
    carve_graph_slots(image, AI_GRAPH_NEIGHBOURS, be32(image + SCREEN_BACK_PTR));
    wr16(image + COMPUTER_VIEW_SHOWN, 1);
}

/* the three movement classes' neighbour-slot pointers at `pointers`, AI_GRAPH_SLOTS_BYTES apart from `slots` (the
 * original's inline code at $1ECC8 in computer_view_update and at $1EDFE in computer_turn) */
void carve_graph_slots(uint8_t *image, uint32_t pointers, uint32_t slots)
{
    for (uint32_t class = 0; class < AI_MOVE_CLASSES; class++, slots += AI_GRAPH_SLOTS_BYTES)
        wr32(image + pointers + 4 * class, slots);
}

/* the minimap's kind mask: every kind when VIEW_STATE_A says all, else VIEW_STATE_B's with the two always shown */
static void overview_kinds(uint8_t *image)
{
    wr16(image + VIEW_STATE_C, be16(image + VIEW_STATE_A) ? OVERVIEW_ALL_KINDS : (uint16_t)(be16(image + VIEW_STATE_B) | OVERVIEW_FIXED_KINDS));
}

/* poll_select_input until nothing is down, each poll a scheduled-write wait's iteration (wait_select_released's
 * loop, as overview_screen's polls are all counted); 0 once the kit's cap is spent */
static int overview_released(uint8_t *image)
{
    uint16_t pressed;
    do
        if (!select_poll(image, &pressed))
            return 0;
    while (pressed);
    return 1;
}

/* overview_screen's choices: a hotkey or a right click on the legend picks one, a left click on the legend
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
static void cycle_minimap_tide(uint8_t *image)
{
    switch ((int16_t)be16(image + MINIMAP_TIDE)) {
    case 0:
        wr16(image + MINIMAP_TIDE, 2), wr16(image + MINIMAP_HIGH_WATER, 1), wr16(image + MINIMAP_LOW_WATER, 0);
        break;
    case 1:
        wr16(image + MINIMAP_TIDE, 0), wr16(image + MINIMAP_HIGH_WATER, 0), wr16(image + MINIMAP_LOW_WATER, 0);
        break;
    case 2:
        wr16(image + MINIMAP_TIDE, 1), wr16(image + MINIMAP_HIGH_WATER, 0), wr16(image + MINIMAP_LOW_WATER, 1);
        break;
    }
}

/* one choice (a hotkey's or a right click's on the legend); 1 when the overview must be redrawn, else `redraw` */
static int16_t overview_choose(uint8_t *image, int16_t choice, int16_t x, int16_t y, int16_t redraw, int16_t *running)
{
    if (choice >= OV_PLAYER_1 && choice <= OV_PLAYER_4) {
        image[VIEW_STATE_F + 1] ^= (uint8_t)(1 << choice);
        return 1;
    }
    if (choice >= OV_KIND_FIRST && choice <= OV_KIND_LAST) {
        wr16(image + VIEW_STATE_B, be16(image + VIEW_STATE_B) ^ be16(image + (LEGEND_KIND_BITS + 2u * (uint32_t)(choice - OV_KIND_BASE))));
        return 1;
    }
    switch (choice) {
    case OV_ALL_KINDS:
        image[VIEW_STATE_A + 1] ^= 1;
        return 1;
    case OV_HIGH_WATER:                          /* high water on or off, unless low water is on */
        if (be16(image + MINIMAP_LOW_WATER))
            return redraw;
        image[MINIMAP_HIGH_WATER + 1] ^= 1;
        wr16(image + MINIMAP_TIDE, be16(image + MINIMAP_HIGH_WATER) ? 2 : 0);
        return 1;
    case OV_LOW_WATER:
        if (be16(image + MINIMAP_HIGH_WATER))
            return redraw;
        image[MINIMAP_LOW_WATER + 1] ^= 1;
        wr16(image + MINIMAP_TIDE, be16(image + MINIMAP_LOW_WATER) ? 1 : 0);
        return 1;
    case OV_ZONES:
        image[VIEW_STATE_D + 1] ^= 1;
        return 1;
    case OV_LEAVE:
        *running = 0;
        overview_released(image);
        return redraw;
    case OV_MINIMAP_CLICK:
        minimap_click_to_view(image, x, y);
        return 1;
    }
    return redraw;
}

/* a left click on the legend: a kind's (or the zones') minimap shown as a preview while the button is held */
static void overview_preview(uint8_t *image, int16_t choice)
{
    uint16_t kinds = be16(image + VIEW_STATE_C), zones = be16(image + VIEW_STATE_D);
    if (choice == OV_ZONES)
        image[VIEW_STATE_D + 1] ^= 1;
    else
        wr16(image + VIEW_STATE_C, kinds ^ be16(image + (LEGEND_KIND_BITS + 2u * (uint32_t)(choice - OV_KIND_BASE))));
    set_mouse_hidden(image, 1);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    draw_minimap(image);
    wr16(image + VIEW_STATE_C, kinds);           /* (the zones path restores a stale word the original never set: the loop's
                                                  * tail recomputes VIEW_STATE_C before anything reads it) */
    uint16_t pressed;
    do {
        swap_screens(image);
        for (int vbl = 0; vbl < PREVIEW_VBLS; vbl++)
            xbios_vsync(image);
        if (!select_poll(image, &pressed))
            return;
    } while (pressed);
    set_mouse_hidden(image, 0);
    wr16(image + VIEW_STATE_D, zones);
}

/* $1B952: the overview -- the whole board as a minimap with its legend, the board's view framed on it -- until Esc,
 * the legend's leave button or the turn timer: hotkeys and right clicks on the legend pick the players, kinds,
 * tide and zones shown (or, on the minimap, move the view there), left clicks preview while held. Then the
 * cursor, scroll and panel buttons are put back and the view follows the frame. Every poll of poll_select_input
 * and the hotkey's release go through the kit's scheduled-write model. The first pass's redraw flag is the original's
 * d4, which it never clears first: whatever its caller left there (include/regs.h). Nonzero, the first pass draws the
 * overview in full and then waits for a release. */
void overview_screen(uint8_t *image)
{
    uint32_t cursor = set_mouse_cursor_shape(image, CURSOR_SHAPE_KEEP, 0);
    set_mouse_cursor_shape(image, OVERVIEW_CURSOR_SHAPE, 0);
    uint16_t scroll_x = be16(image + BOARD_SCROLL_X), scroll_y = be16(image + BOARD_SCROLL_Y);
    wr16(image + BOARD_SCROLL_Y, 0);
    wr16(image + BOARD_SCROLL_X, 0);
    uint16_t buttons = be16(image + PANEL_BUTTONS_ENABLED);
    wr16(image + PANEL_BUTTONS_ENABLED, 0);
    overview_kinds(image);
    tide_colours(image);
    int16_t view_row = (int16_t)be16(image + VIEW_ROW), view_col = (int16_t)be16(image + VIEW_COL);
    wr16(image + MINIMAP_FRAME_X, (uint16_t)(view_row * MINIMAP_COL_PIXELS + MINIMAP_LEFT_EVEN));
    if (view_col & 1)
        wr16(image + MINIMAP_FRAME_X, (uint16_t)(be16(image + MINIMAP_FRAME_X) - (MINIMAP_LEFT_EVEN - MINIMAP_LEFT_ODD)));
    wr16(image + MINIMAP_FRAME_Y, (uint16_t)(view_col * MINIMAP_ROW_PIXELS + MINIMAP_TOP));
    wr16(image + MINIMAP_FRAME_W, OVERVIEW_FRAME_W);
    wr16(image + MINIMAP_FRAME_H, OVERVIEW_FRAME_H);
    draw_overview(image, 1);
    swap_screens(image);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    int16_t running = 1, redraw = reg_low(fmp_regs.d4), x = 0, y = 0;
    while (running) {
        int16_t choice = -1;
        for (unsigned k = 0; k < sizeof overview_keys / sizeof overview_keys[0]; k++)
            if (image[LAST_KEY] == overview_keys[k].key)
                choice = overview_keys[k].choice;
        if (choice >= 0) {
            redraw = overview_choose(image, choice, x, y, redraw, &running);
        } else {
            if (image[LAST_KEY] == OVERVIEW_TIDE_KEY) {
                cycle_minimap_tide(image);
                if (!sched_wait8(image, LAST_KEY, 0, TIDE_KEY_UP_WAIT_PC))
                    return;
                redraw = 1;
            }
            uint16_t pressed;
            if (!select_poll(image, &pressed))
                return;
            if (pressed == SELECT_RIGHT) {
                x = (int16_t)be16(image + MOUSE_X), y = (int16_t)be16(image + MOUSE_Y);
                choice = find_rect_at(image, x, y, OVERVIEW_LEGEND_RECTS);
                if (choice >= 0 && choice < OV_CHOICES)
                    redraw = overview_choose(image, choice, x, y, redraw, &running);
            } else {
                if (!select_poll(image, &pressed))
                    return;
                if (pressed == SELECT_LEFT) {
                    x = (int16_t)be16(image + MOUSE_X), y = (int16_t)be16(image + MOUSE_Y);
                    choice = find_rect_at(image, x, y, OVERVIEW_LEGEND_RECTS);
                    if ((choice >= OV_KIND_FIRST && choice <= OV_KIND_LAST) || choice == OV_ZONES) {
                        overview_preview(image, choice);
                        redraw = 1;
                    }
                }
            }
        }
        overview_kinds(image);
        if (image[LAST_KEY] == SCANCODE_ESC)
            running = 0;
        draw_overview(image, redraw);
        wr16(image + TEXT_OPAQUE, TEXT_OPAQUE_ON);
        set_text_colours(image, OVERVIEW_TIMER_INK, OVERVIEW_TIMER_PAPER);
        draw_timer(image, OVERVIEW_TIMER_X, OVERVIEW_TIMER_Y);
        int16_t frame_x = (int16_t)be16(image + MINIMAP_FRAME_X), frame_y = (int16_t)be16(image + MINIMAP_FRAME_Y);
        draw_rect(image, frame_x, frame_y, (int16_t)(frame_x + (int16_t)be16(image + MINIMAP_FRAME_W)),
                  (int16_t)(frame_y + (int16_t)be16(image + MINIMAP_FRAME_H)), OVERVIEW_FRAME_COLOUR);
        swap_screens(image);
        if (redraw) {
            redraw = 0;
            if (!overview_released(image))
                return;
        }
        if (be16(image + TIMER_EVENT))
            running = 0;
    }
    wr16(image + PANEL_BUTTONS_ENABLED, buttons);
    set_mouse_cursor_shape(image, CURSOR_SHAPE_CUSTOM, cursor);
    wr16(image + BOARD_SCROLL_X, scroll_x);
    wr16(image + BOARD_SCROLL_Y, scroll_y);
    wr16(image + VIEW_COL, (uint16_t)(int16_t)((int16_t)(be16(image + MINIMAP_FRAME_Y) - MINIMAP_TOP) / MINIMAP_ROW_PIXELS));
    /* the parity offsets the other way round from the frame's (an odd column's row from 10, not 7), as the original */
    int16_t left = (be16(image + VIEW_COL) & 1) ? MINIMAP_LEFT_EVEN : MINIMAP_LEFT_ODD;
    wr16(image + VIEW_ROW, (uint16_t)(int16_t)((int16_t)(be16(image + MINIMAP_FRAME_X) - left) / MINIMAP_COL_PIXELS));
}
