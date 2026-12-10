/* The game's set-up, turn bookkeeping and main loop. Native (batch 158): vector_octant through begin_player_turn,
 * the Timer C handler and the turn marker's blink, verified on target by atari/splice/test_splice.py (gen_hex.py,
 * gen_players.py and the turn batches); handle_hotkeys onwards still on the image model. */
#include "machine.h"
#include "hex.h"
#include "players.h"
#include "units.h"
#include "crt0.h"
#include "scores.h"
#include "misc.h"
#include "cargo.h"
#include "screen.h"
#include "tos.h"
#include "cursor.h"
#include "panels.h"
#include "sound.h"
#include "text.h"
#include "menu.h"
#include "gfx.h"
#include "sched.h"
#include "board_view.h"
#include "sprites.h"
#include "turn.h"
#include "pathfind.h"
#include "ai_script.h"
#include "ikbd.h"
#include "regs.h"
#include "fmp_at.h"

/* per pair of player kinds (0 human, 1-6 a computer), whether they start allied */
FMP_AT(0x28e7c) const uint8_t kind_alliances[PLAYER_KINDS][PLAYER_KINDS] = {
    {0, 0, 0, 0, 0, 0, 0},
    {0, 1, 0, 1, 0, 0, 1},
    {0, 0, 1, 1, 1, 0, 1},
    {0, 1, 1, 1, 0, 0, 0},
    {0, 0, 1, 0, 1, 0, 1},
    {0, 0, 0, 0, 0, 1, 0},
    {0, 1, 1, 0, 1, 0, 1},
};
/* the info views' button tables at the panel's (0, 0) (find_rect_at's format; the tables tile up to the next) */
FMP_AT(0x291a4) const int16_t common_view_layout[COMMON_VIEW_ENTRIES][RECT_ENTRY_WORDS] = {
    {0, 0, 31, 32, 63},
    {1, 32, 63, 32, 63},
    {7, 23, 42, 0, 31},
    {8, 0, 22, 0, 31},
    {-1, 0, 0, 0, 0},
};
FMP_AT(0x291d6) const int16_t layer_view_layout[TRANSPORTER_VIEW_ENTRIES][RECT_ENTRY_WORDS] = {
    {0, 0, 31, 32, 63},
    {1, 32, 63, 32, 63},
    {2, 64, 95, 32, 63},
    {3, 96, 127, 32, 63},
    {7, 23, 42, 0, 31},
    {8, 0, 22, 0, 31},
    {-1, 0, 0, 0, 0},
    {0, 0, 0, 0, 0},
};
FMP_AT(0x29226) const int16_t barge_view_layout[TRANSPORTER_VIEW_ENTRIES][RECT_ENTRY_WORDS] = {
    {0, 0, 31, 32, 63},
    {1, 32, 63, 32, 63},
    {2, 64, 95, 32, 63},
    {3, 96, 127, 32, 63},
    {7, 23, 42, 0, 31},
    {8, 0, 22, 0, 31},
    {-1, 0, 0, 0, 0},
    {0, 0, 0, 0, 0},
};
/* ...and where begin_unit_list_view places them */
FMP_AT(0x2a9f0) int16_t barge_view_buttons[TRANSPORTER_VIEW_ENTRIES][RECT_ENTRY_WORDS];
FMP_AT(0x2aa40) int16_t layer_view_buttons[TRANSPORTER_VIEW_ENTRIES][RECT_ENTRY_WORDS];
FMP_AT(0x2ab12) int16_t common_view_buttons[COMMON_VIEW_ENTRIES][RECT_ENTRY_WORDS];
FMP_AT(0x2a938) uint8_t *blink_saved_back;
FMP_AT(0x2a93c) int16_t blink_colour;

/* $10214: the hex direction 0..5 of a vector, from its signs alone */
uint32_t vector_octant(int16_t dx, int16_t dy)
{
    if (dy == 0)
        return dx > 0 ? 1 : 4;
    if (dy < 0)
        return dx > 0 ? 0 : 5;
    return dx > 0 ? 2 : 3;
}

/* $1159E: players 0..num_players inclusive, slot 0 too */
void record_astronef_owners(void)
{
    int16_t players = num_players;
    for (int16_t player = 0; player <= players; player++)
        astronef_owner_at_start[player] = unit_record_at(player_astronef[player])[UNIT_OWNER];
}

/* $113A6: every combat unit (type <= turret, compared unsigned) gets its shots back */
void reset_shots(void)
{
    uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT)
        if (unit[UNIT_TYPE] <= TURRET)
            unit[UNIT_SHOTS] = SHOTS_PER_TURN;
}

/* $10F6E: player p's bit is 0x10 << (p - 1); the others' bits, hard-coded, are the remaining three */
void init_player_bits(void)
{
    static const uint16_t others[] = {0xe0, 0xd0, 0xb0, 0x70};
    for (int player = 1; player <= MAX_PLAYERS; player++)
        other_players_bits[player] = (int16_t)others[player - 1];
    for (int player = 1; player <= MAX_PLAYERS; player++)
        player_bit[player] = (uint16_t)(FIRST_PLAYER_BIT << (player - 1));
}

/* $11518: players p, q (1..num_players) start allied when their kinds' entry in the 7x7 table is set;
 * both halves of the matrix are written */
void init_alliances(void)
{
    int16_t players = num_players;
    for (int16_t p = 1; p <= players; p++)
        for (int16_t q = 1; q <= players; q++) {
            if (!kind_alliances[player_is_computer[p]][player_is_computer[q]])
                continue;
            alliance_matrix[q][p] = 1;
            alliance_matrix[p][q] = 1;
        }
}

/* the words a player's view record keeps, in its order (the record's last word is cleared on a save) */
static int16_t *const view_words[] = {
    &panel_x, &panel_y, &view_all_kinds, &view_kinds, &minimap_kinds, &view_hex_marks, &minimap_show_zones,
    &panel_buttons_enabled, &view_players, &view_col, &view_row,
};
#define VIEW_WORDS          ((int)(sizeof view_words / sizeof view_words[0]))

/* word `i` of `player`'s view record (a byte array: read and written as the big-endian words it holds) */
static uint8_t *view_record_word(int16_t player, int i)
{
    return player_view_state[player] + 2 * i;
}

/* $114B8: the turn and view globals into the player's 24-byte record (the last word cleared) */
void save_player_state(int16_t player)
{
    for (int i = 0; i < VIEW_WORDS; i++)
        wr16(view_record_word(player, i), (uint16_t)*view_words[i]);
    wr16(view_record_word(player, VIEW_WORDS), 0);
}

/* $1136E: the countdown is time_limit x 12000 timer-C ticks (a minute a unit at 200 Hz, muls.w), the
 * minutes digit starts at the limit, everything else is cleared, and the timer starts */
void start_turn_timer(void)
{
    timer_running = 0;
    second_ticks = 0;
    timer_seconds = 0;
    int16_t limit = time_limit;
    timer_minutes = limit;
    timer_tens = 0;
    timer_unused = 0;
    turn_countdown = (int32_t)limit * TICKS_PER_MINUTE;
    timer_event = 0;
    timer_running = 1;
}

/* one of the clock's digits counted down; below 0 it takes `reload` and 1 is returned (a borrow from the next) */
static int count_down(volatile int16_t *digit, int16_t reload)
{
    int16_t value = (int16_t)(*digit - 1);
    *digit = value;
    if (value >= 0)
        return 0;
    *digit = reload;
    return 1;
}

/* $25956: once a second while the computer plays (timer_c_handler): the turn marker's box on the FRONT screen filled
 * in the current player's colour, or BLINK_OFF_COLOUR on the other phase -- the phase bit (blink_phase's low byte's
 * bit 0) flipped each time. fill_rect draws to the back screen, so the pointer is swapped for it and put back. */
void blink_turn_marker(void)
{
    blink_colour = blink_phase ? BLINK_OFF_COLOUR : player_colours[current_player];
    blink_phase ^= 1;                            /* the original's bchg on the word's low byte */
    blink_saved_back = screen_back;
    screen_back = screen_front;
    fill_rect(BLINK_BOX_X0, BLINK_BOX_Y0, BLINK_BOX_X1, BLINK_BOX_Y1, blink_colour);
    screen_back = blink_saved_back;
}

/* $1955C (IRQ, Timer C, 200 Hz): timer_ticks counted; while the turn timer runs, a second each TIMER_C_RATE ticks --
 * the marker blinked while the computer's view is up (last_key on the skip key marks skip_requested; the flag is
 * dropped around the blink so it is not re-entered), the clock's seconds, tens and minutes counted down (minutes
 * stopping at 0) -- and the turn's countdown, timer_event 2 when it runs out. Then the original chains to the vector
 * it replaced (saved_timer_c_vector), whose `rte` ends the interrupt; the C returns. */
void timer_c_handler(void)
{
    timer_ticks = timer_ticks + 1;
    if (!timer_running)
        return;
    uint16_t ticks = (uint16_t)(second_ticks + 1);
    second_ticks = (int16_t)ticks;
    if (ticks >= TIMER_C_RATE) {
        second_ticks = (int16_t)(ticks - TIMER_C_RATE);
        if (computer_view_shown) {
            if (last_key == SKIP_KEY)
                skip_requested = 1;
            computer_view_shown = 0;
            blink_turn_marker();
            computer_view_shown = 1;
        }
        if (count_down(&timer_seconds, TIMER_SECONDS_RELOAD) && count_down(&timer_tens, TIMER_TENS_RELOAD))
            count_down(&timer_minutes, 0);
    }
    uint32_t left = (uint32_t)turn_countdown - 1;
    turn_countdown = (int32_t)left;
    if (!left)
        timer_event = TIMER_EVENT_EXPIRED;
}

/* $11192: the computer's answer to ask_take_off */
uint32_t return_zero(void)
{
    return 0;
}

/* $11442: the inverse of save_player_state, then the panel's button rects moved to the panel */
void load_player_view(int16_t player)
{
    for (int i = 0; i < VIEW_WORDS; i++)
        *view_words[i] = (int16_t)be16(view_record_word(player, i));
    translate_rect_table(panel_x, panel_y, (uint8_t *)panel_buttons, (const uint8_t *)panel_buttons_template);
}

/* $1096A: a new game -- the board maps, alliances (each player allied with itself) and per-player tallies
 * cleared, the tide normal */
void reset_game_state(void)
{
    game_over = 0;
    crt_memset(unit_map, BOARD_HEXES, 0);
    crt_memset((uint8_t *)hex_flags, BOARD_HEXES * HEX_FLAG_BYTES, 0);
    crt_memset(pontoon_map, BOARD_HEXES, 0);
    crt_memset(zone_overlay_map, BOARD_HEXES, 0);
    crt_memset((uint8_t *)alliance_matrix, ALLIANCE_MATRIX_BYTES, 0);
    crt_memset((uint8_t *)deploy_by_hand, LANDING_STATE_BYTES, 0);
    for (int16_t player = 1; player <= MAX_PLAYERS; player++) {
        crt_memset(ai_hex_scores[player], BOARD_HEXES, 0);
        ai_commands[player][0] = 0;
        player_units_aboard[player] = 0;
        player_ore_aboard[player] = 0;
        alliance_matrix[player][player] = 1;
    }
    tide = 0;
    map_current = map_normal;
    ore_tally_only = 0;
    hex_overlay_on = 0;
    game_setting_c = 1;
    game_setting_d = GAME_SETTING_D_START;
}

/* $1119C: the on-board neighbours of (col, row), except (skip_col, skip_row), as (col, row) word pairs from
 * `out`; returns the end */
int16_t *collect_neighbour_hexes(int16_t col, int16_t row, int16_t skip_col, int16_t skip_row, int16_t *out)
{
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(&next_col, &next_row, dir);
        if (next_col == skip_col && next_row == skip_row)
            continue;
        *out++ = next_col;
        *out++ = next_row;
    }
    return out;
}

/* $11212: the hexes around a unit, HEX_LIST_END-terminated: around each hex of a barge (the other one left
 * out); for a turret or an astronef, around each of the astronef's turrets (intact ones only, unless `all`
 * is 1), the astronef's own hex left out; else around its hex */
void unit_neighbour_hexes(const uint8_t *unit, int16_t *out, int16_t all)
{
    int16_t col = (int8_t)unit[UNIT_COL], row = (int8_t)unit[UNIT_ROW];
    switch (unit[UNIT_TYPE]) {
    case BARGE: {
        int16_t col2 = (int8_t)unit[UNIT_COL2], row2 = (int8_t)unit[UNIT_ROW2];
        out = collect_neighbour_hexes(col, row, col2, row2, out);
        out = collect_neighbour_hexes(col2, row2, col, row, out);
        break;
    }
    case TURRET: case ASTRONEF: {
        const uint8_t *astronef = unit_record_at(player_astronef[unit[UNIT_SLOT]]);
        uint8_t slot = astronef[UNIT_SLOT];
        for (int16_t i = 0; i < TURRETS_PER_ASTRONEF; i++) {
            const uint8_t *turret = unit_record_at(player_turrets[slot][i]);
            if ((turret[UNIT_FLAGS] & FLAG_DESTROYED) && all != 1)
                continue;
            out = collect_neighbour_hexes((int8_t)turret[UNIT_COL], (int8_t)turret[UNIT_ROW], (int8_t)astronef[UNIT_COL],
                                          (int8_t)astronef[UNIT_ROW], out);
        }
        break;
    }
    default:
        out = collect_neighbour_hexes(col, row, NO_HEX, NO_HEX, out);
    }
    *out = HEX_LIST_END;
}

/* $10E78: each of the player's units not carried, turrets and astronefs aside, gets the flags byte
 * FLAG_STUCK when the tide makes its hex (either hex of a barge) one it may not stand on -- a hex_flags bit
 * of its type or of another player's -- else FLAG_FREE */
void update_unit_stuck_flags(int16_t player)
{
    uint8_t *unit = unit_first;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = unit[UNIT_TYPE];
        if (unit[UNIT_OWNER] != (uint16_t)player || (unit[UNIT_FLAGS] & FLAG_CARRIED))
            continue;
        int16_t barred = (int16_t)(unit_terrain_masks[type] | other_players_bits[player]);
        uint8_t flags = FLAG_FREE;
        if (type == BARGE) {
            if (!(uint16_t)hex_flags_clear((int8_t)unit[UNIT_COL2], (int8_t)unit[UNIT_ROW2], barred))
                flags = FLAG_STUCK;
        } else if (type == ASTRONEF || type == TURRET) {
            continue;
        }
        if (!(uint16_t)hex_flags_clear((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW], barred))
            flags = FLAG_STUCK;
        unit[UNIT_FLAGS] = flags;
    }
}

/* $10F32: once per other active player, update_unit_stuck_flags -- of `player` itself every time (the
 * original passes its own argument, not the loop's player) */
void update_others_stuck_flags(int16_t player)
{
    for (int16_t other = 1; other <= num_players; other++)
        if (player_active[other] && other != player)
            update_unit_stuck_flags(player);
}

/* $1140A: the 26 turns' tides, random16 % 3 each */
void randomize_tides(void)
{
    for (int turn = 0; turn < TIDE_SCHEDULE_TURNS; turn++)
        tide_schedule[turn] = (uint8_t)(random16() % TIDES);
}

/* $10006: the panel's button table placed at (dx, dy) (translate_rect_table), the hexes around the unit listed
 * twice -- all turrets (near_ring_hexes) and intact ones (turret_ring_hexes) -- and the table made the active
 * one; returns rect_dst */
int16_t *begin_unit_list_view(int16_t dx, int16_t dy, const uint8_t *unit, int16_t *rect_dst, const int16_t *rect_src)
{
    translate_rect_table(dx, dy, (uint8_t *)rect_dst, (const uint8_t *)rect_src);
    unit_neighbour_hexes(unit, near_ring_hexes, 1);
    unit_neighbour_hexes(unit, turret_ring_hexes, 0);
    active_buttons = rect_src;
    return rect_dst;
}

/* $10058: the info view of a selected unit, by type: a barge's, a layer's (the reserve counted first), an
 * astronef's or turret's (its slot's hold list sorted and counted into player_hold_counts), else the common
 * one -- each a button table placed at (dx, dy) by begin_unit_list_view, whose result it passes on (the
 * callers read D0) */
int16_t *show_unit_info(int16_t dx, int16_t dy, const uint8_t *unit)
{
    int16_t *dst = common_view_buttons[0];
    const int16_t *src = common_view_layout[0];
    switch (unit[UNIT_TYPE]) {
    case BARGE:
        dst = barge_view_buttons[0], src = barge_view_layout[0];
        break;
    case LAYER:
        count_reserve_units();
        dst = layer_view_buttons[0], src = layer_view_layout[0];
        break;
    case TURRET: case ASTRONEF: {
        uint8_t slot = unit[UNIT_SLOT];
        uint8_t *list = player_unit_lists[slot];
        CALL_WITH_REG_WORD(fmp_regs.d5, dy, sort_unit_list(list));   /* the original keeps dy in d5 */
        player_hold_counts[slot] = count_unit_list(list);
        dst = astronef_view_buttons[0], src = astronef_view_layout[0];
        break;
    }
    }
    return begin_unit_list_view(dx, dy, unit, dst, src);
}

/* $11B7E: two seconds, as 100 Vsyncs */
void wait_2s(void)
{
    for (int16_t frame = 0; frame < WAIT_2S_FRAMES; frame++)
        xbios_vsync();
}

/* $10450: once every button and key is up (wait_input_released, its two reads scheduled-write polls), Vsyncs until
 * a mouse button or a key is down, four seconds at most (the IKBD interrupt writes both bytes) */
void wait_click_or_4s(void)
{
    if (!input_released_polled())
        return;                                       /* the kit's cap ran out: the case is void */
    for (int16_t frame = 0; frame < CLICK_WAIT_FRAMES; frame++) {
        xbios_vsync();
        if (mouse_buttons || last_key)
            return;
    }
}

/* $113D8: any looping sample ended, action_mode set, and the mode's cursor shape put up */
void set_action_mode(int16_t mode)
{
    stop_looping_sample();
    action_mode = mode;
    set_mouse_cursor_shape(CURSOR_SHAPE_CUSTOM, mode_cursor_shapes[mode]);
}

/* $10888: `player`'s turn begins -- their view and panel back, a human's four panel rows on the last turn, the
 * spent and bonus points zeroed, the board drawn, their name shown, the turn timer started, every unit's shots
 * back, and the board drawn again */
void begin_player_turn(int16_t player)
{
    load_player_view(player);
    if (turn_number == LAST_TURN && !player_is_computer[player])
        panel_buttons_enabled = LAST_TURN_PANEL_ROWS;
    action_points_spent = 0;
    bonus_action_points = 0;
    redraw_board();
    show_player_banner();
    start_turn_timer();
    reset_shots();
    redraw_board();
}

/* handle_hotkeys' waits for the key's release (LAST_KEY, which the IKBD interrupt writes), each at the instruction
 * re-reading it, and the easter egg's wait for a press */
#define SCORES_KEY_UP_WAIT_PC   0x14ddeu
#define PANEL_KEY_UP_WAIT_PC    0x14cfcu
#define OVERLAY_KEY_UP_WAIT_PC  0x14ceau
#define OVERVIEW_KEY_UP_WAIT_PC 0x14cd6u
#define LOOK_KEY_UP_WAIT_PC     0x14d16u
#define EGG_KEY_UP_WAIT_PC      0x14d98u
#define EGG_KEY_DOWN_WAIT_PC    0x14da0u
#define PAUSE_KEY_UP_WAIT_PC    0x14dccu

/* the key's release waited for at `site`; 0 once the kit's cap is spent (the case is void) */
static int key_released(uint8_t *image, uint32_t site)
{
    return sched_wait8(image, LAST_KEY, 0, site);
}

/* the pause key's easter egg: best.pak and the credit over it until the key is released and another pressed,
 * then the dimmed palette back and the board redrawn */
static void pause_easter_egg(uint8_t *image)
{
    show_pak_screen((const char *)(image + EGG_PAK));
    gprintf(0, EGG_LINE_1_Y, screen_back, (const char *)(image + EGG_LINE_1), image);
    gprintf(0, EGG_LINE_2_Y, screen_back, (const char *)(image + EGG_LINE_2), image);
    swap_screens();
    if (!key_released(image, EGG_KEY_UP_WAIT_PC))
        return;
    uint16_t key;
    do {
        if (!sched_poll16(image, LAST_KEY, EGG_KEY_DOWN_WAIT_PC, &key))
            return;
    } while (!(key >> 8));                       /* LAST_KEY is the word's high byte */
    xbios_setpalette(image + PAUSE_PALETTE);
    redraw_board();
}

/* $14CB8: the turn loop's hotkeys -- R the scores, P pause (the timer stopped under a dimmed palette, or running
 * again; one pause in ten, with the game disk in, the easter egg), KEY_VIEW_* (G H B N) scroll the view a
 * hex, KEY_PANEL toggles the status panel, KEY_OVERLAY / KEY_OVERLAY_2 the hex overlay, KEY_OVERVIEW / _2 the
 * overview screen, KEY_LOOK a free look (the timer event set when it asks); each then waits for the key's
 * release. 1 when the key was one that needs the board redrawn. It leaves d4 alone, so the overview's first redraw
 * flag is its caller's d4 (include/regs.h). */
int32_t handle_hotkeys(uint8_t *image)
{
    switch (image[LAST_KEY]) {
    case KEY_SCORES:
        draw_scores();
        key_released(image, SCORES_KEY_UP_WAIT_PC);
        return 1;
    case KEY_PAUSE:
        if (be16(image + TIMER_RUNNING)) {
            xbios_setpalette(image + PAUSE_PALETTE);
            wr16(image + TIMER_RUNNING, 0);
            if ((int16_t)random16() % EGG_ODDS == 0 && (int16_t)game_disk_present())
                pause_easter_egg(image);
        } else {
            xbios_setpalette(image + GAME_PALETTE);
            wr16(image + TIMER_RUNNING, 1);
        }
        key_released(image, PAUSE_KEY_UP_WAIT_PC);
        return 0;
    case KEY_VIEW_UP:
        if ((int16_t)be16(image + VIEW_ROW) > 0)
            wr16(image + VIEW_ROW, (uint16_t)(be16(image + VIEW_ROW) - 1));
        return 1;
    case KEY_VIEW_LEFT:
        if ((int16_t)be16(image + VIEW_COL) > 0)
            wr16(image + VIEW_COL, (uint16_t)(be16(image + VIEW_COL) - 1));
        return 1;
    case KEY_VIEW_RIGHT:
        if ((int16_t)be16(image + VIEW_COL) < VIEW_MAX_COL)
            wr16(image + VIEW_COL, (uint16_t)(be16(image + VIEW_COL) + 1));
        return 1;
    case KEY_VIEW_DOWN:
        if ((int16_t)be16(image + VIEW_ROW) < VIEW_MAX_ROW)
            wr16(image + VIEW_ROW, (uint16_t)(be16(image + VIEW_ROW) + 1));
        return 1;
    case KEY_PANEL:
        image[STATUS_PANEL_SHOWN + 1] ^= 1;
        key_released(image, PANEL_KEY_UP_WAIT_PC);
        return 0;
    case KEY_OVERLAY:
    case KEY_OVERLAY_2:
        image[GAME_SETTING_B + 1] ^= 1;
        key_released(image, OVERLAY_KEY_UP_WAIT_PC);
        return 1;
    case KEY_OVERVIEW:
    case KEY_OVERVIEW_2:
        set_mouse_hidden(0);
        overview_screen();
        key_released(image, OVERVIEW_KEY_UP_WAIT_PC);
        return 1;
    case KEY_LOOK:
        if (look_at_board())
            wr16(image + TIMER_EVENT, 1);
        key_released(image, LOOK_KEY_UP_WAIT_PC);
        return 0;
    }
    return 0;
}

/* $1028E: the board drawn with `map` (the tide's), "ROUND 00" over it, the tide sound (sfx_09 rising for a nonzero
 * `rising`, sfx_09_b falling), and the result dissolved in from the back screen */
void draw_tide_banner(uint8_t *image, int16_t rising, uint32_t map)
{
    int16_t col = (int16_t)be16(image + VIEW_COL), row = (int16_t)be16(image + VIEW_ROW);
    draw_terrain(image + map, col, row, 1);
    draw_board_units(col, row);
    show_message(round_banner);
    if (rising)
        sfx_09();
    else
        sfx_09_b();
    dissolve_screen(screen_front, screen_back);
}

/* $10250: the tide's map made current (TIDE 0 normal, 1 low, else high), pontoons left unconnected dropped, then
 * the tide banner on it */
void apply_tide(uint8_t *image, int16_t rising)
{
    uint16_t tide = be16(image + TIDE);
    uint32_t map = tide == TIDE_NORMAL ? MAP_NORMAL_PTR : tide == TIDE_LOW ? MAP_LOW_PTR : MAP_HIGH_PTR;
    wr32(image + MAP_CURRENT_PTR, be32(image + map));
    drop_unconnected_pontoons();
    draw_tide_banner(image, rising, be32(image + MAP_CURRENT_PTR));
}

/* the player loops as the original's: CURRENT_PLAYER itself stepped from 1 while it is <= NUM_PLAYERS (signed) */
static void first_player(uint8_t *image) { wr16(image + CURRENT_PLAYER, 1); }
static int current_player_listed(const uint8_t *image)
{
    return (int16_t)be16(image + CURRENT_PLAYER) <= (int16_t)be16(image + NUM_PLAYERS);
}
static void next_player(uint8_t *image) { wr16(image + CURRENT_PLAYER, (uint16_t)(be16(image + CURRENT_PLAYER) + 1)); }

/* turn_landing's busy-wait on SAMPLE_PLAYING before each player's turn (the original's re-read of it) */
#define LANDING_TURN_SAMPLE_WAIT_PC 0x1033eu
#define BOARD_SCROLL_PLAY           8         /* both board scroll offsets once the landing turn is over */

/* $102F0: the landing turn (turn 1): the round's banner and a click or 4 s, then for each player their intact turrets
 * counted (TURRETS_LEFT) and, when active, after a release and the sound's end, their turn begun and a landing site
 * chosen: by hand (human_choose_landing) for a human, else drawn (computer_choose_landing) -- a computer whose
 * landing was cut short (-1) picks by hand and is marked to deploy by hand too (DEPLOY_BY_HAND). The site is recorded,
 * its ore cleared, VIEW_STATE_E put back and the player's state saved. Then the board's scroll set, the status panel
 * put away and the board redrawn, CURRENT_PLAYER left on the last player. The site lives in the original's d4, which
 * the human picker's overview reads uncleared (include/regs.h): the last site, at first the caller's d4. */
static void choose_landing_sites(uint8_t *image);

void turn_landing(uint8_t *image)
{
    KEEPING_REG(fmp_regs.d4, choose_landing_sites(image));   /* the original's move.l d4,-(sp) */
}

static void choose_landing_sites(uint8_t *image)
{
    show_round_banner();
    wait_click_or_4s();
    int16_t site = 0;
    for (first_player(image); current_player_listed(image); next_player(image)) {
        int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
        uint32_t word = (uint32_t)((int32_t)player * 2);
        wr16(image + TURRETS_LEFT + word, (uint16_t)count_turrets_left(player));
        if (!be16(image + PLAYER_ACTIVE + word))
            continue;
        if (!select_released_polled())
            return;
        uint16_t playing;
        do
            if (!sched_poll16(image, SAMPLE_PLAYING, LANDING_TURN_SAMPLE_WAIT_PC, &playing))
                return;
        while (playing);
        begin_player_turn(player);
        int16_t astronef_no = (int16_t)be16(image + PLAYER_ASTRONEF + word);
        uint32_t turrets = PLAYER_TURRETS + (uint32_t)((int32_t)player * TURRETS_PER_ASTRONEF * 2);
        if (!be16(image + PLAYER_KIND + word)) {
            site = human_choose_landing(astronef_no, LEGACY_WORD(image, turrets));
            reg_word(&fmp_regs.d4, site);
        } else {
            site = computer_choose_landing();
            reg_word(&fmp_regs.d4, site);
            if (site < 0) {
                site = human_choose_landing(astronef_no, LEGACY_WORD(image, turrets));
                reg_word(&fmp_regs.d4, site);
                wr16(image + DEPLOY_BY_HAND + word, 1);
            }
        }
        wr16(image + PLAYER_LANDING_SITE + word, (uint16_t)site);
        clear_ore_in_zone(site);
        wr16(image + VIEW_STATE_E, 0);
        save_player_state(player);
    }
    wr16(image + BOARD_SCROLL_Y, BOARD_SCROLL_PLAY);
    wr16(image + BOARD_SCROLL_X, BOARD_SCROLL_PLAY);
    wr16(image + STATUS_PANEL_SHOWN, 0);
    wr16(image + CURRENT_PLAYER, (uint16_t)(be16(image + CURRENT_PLAYER) - 1));
    redraw_board();
}

/* $10480: the deployment turn: the round's banner, then each active player in turn -- its turn begun, its landing
 * site's zone overlay cleared -- deploys: by hand (human_deploy) for a human or a computer marked in DEPLOY_BY_HAND,
 * else from its deployment file (computer_deploy, not animated), the board redrawn with the step sound and a click or
 * 4 s waited. Shots reset and the player's state saved after each; then the status panel put away and the board
 * redrawn, CURRENT_PLAYER left on the last player. */
void turn_deployment(uint8_t *image)
{
    show_round_banner();
    wait_click_or_4s();
    for (first_player(image); current_player_listed(image); next_player(image)) {
        int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
        uint32_t word = (uint32_t)((int32_t)player * 2);
        if (!be16(image + PLAYER_ACTIVE + word))
            continue;
        if (!select_released_polled())
            return;
        begin_player_turn(player);
        int16_t site = (int16_t)be16(image + PLAYER_LANDING_SITE + word);
        clear_zone_overlay(site);
        set_mouse_hidden(0);
        if (!be16(image + PLAYER_KIND + word) || (int16_t)be16(image + DEPLOY_BY_HAND + word) == 1) {
            human_deploy(player, site);
        } else {
            computer_deploy(player, site, 0);
            redraw_board();
            sfx_04();
            wait_click_or_4s();
        }
        reset_shots();
        save_player_state(player);
    }
    wr16(image + CURRENT_PLAYER, (uint16_t)(be16(image + CURRENT_PLAYER) - 1));
    wr16(image + STATUS_PANEL_SHOWN, 0);
    redraw_board();
}

#define TAKE_OFF_SLOT_LAST 5      /* turn21_take_off_decision walks the astronef slots 1..5, one past MAX_PLAYERS */

/* $10FB6: the turn-21 decision: ASTRONEF_CHOSEN cleared, then each active player in turn (after a release, their turn
 * begun, the cursor shown) answers whether to take off now (ask_take_off). Then each that said yes, after a release
 * and their turn begun again, sees every chosen astronef slot whose astronef they own take off (the view centred on
 * it, the board redrawn, astronef_take_off), one astronef fewer owned each, inactive at none. The players still
 * active, CURRENT_PLAYER left on the last player. */
int16_t turn21_take_off_decision(uint8_t *image)
{
    int16_t answers[MAX_PLAYERS + 1];                 /* the original's frame words, 1..NUM_PLAYERS */
    for (int16_t player = 1; player <= (int16_t)be16(image + NUM_PLAYERS); player++) {
        wr16(image + (ASTRONEF_CHOSEN + (uint32_t)((int32_t)player * 2)), 0);
        answers[player] = 0;
    }
    for (first_player(image); current_player_listed(image); next_player(image)) {
        int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
        if (!be16(image + (PLAYER_ACTIVE + (uint32_t)((int32_t)player * 2))))
            continue;
        if (!select_released_polled())
            return 0;
        begin_player_turn(player);
        set_mouse_hidden(0);
        answers[player] = ask_take_off(player);
        save_player_state(player);
    }
    for (first_player(image); current_player_listed(image); next_player(image)) {
        int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
        uint32_t word = (uint32_t)((int32_t)player * 2);
        if (!be16(image + (PLAYER_ACTIVE + word)) || !answers[player])
            continue;
        if (!select_released_polled())
            return 0;
        begin_player_turn(player);
        set_mouse_hidden(0);
        for (int16_t slot = 1; slot <= TAKE_OFF_SLOT_LAST; slot++) {
            uint32_t slot_word = (uint32_t)((int32_t)slot * 2);
            uint32_t astronef = unit_record(image, (int16_t)be16(image + (PLAYER_ASTRONEF + slot_word)));
            if (image[astronef + UNIT_OWNER] != be16(image + CURRENT_PLAYER) || !be16(image + (ASTRONEF_CHOSEN + slot_word)))
                continue;
            center_view_on((int8_t)image[astronef + UNIT_COL], (int8_t)image[astronef + UNIT_ROW]);
            redraw_board();
            astronef_take_off(image + astronef);
            uint16_t owned = (uint16_t)(be16(image + (ASTRONEFS_OWNED + word)) - 1);
            wr16(image + (ASTRONEFS_OWNED + word), owned);
            if (!owned)
                wr16(image + (PLAYER_ACTIVE + word), 0);
        }
    }
    int16_t active = 0;
    for (first_player(image); current_player_listed(image); next_player(image))
        if (be16(image + (PLAYER_ACTIVE + (uint32_t)((int32_t)(int16_t)be16(image + CURRENT_PLAYER) * 2))))
            active++;
    wr16(image + CURRENT_PLAYER, (uint16_t)(be16(image + CURRENT_PLAYER) - 1));
    return active;
}

/* ---- start_game ($101BE) and game_main ($10A6E): the game, from its buffers to end_of_game ---- */
#define GAME_DIR_SPR_NAME     FMP_ADDR(0x10e5au)   /* "dir.spr", game_main's own copy in TEXT */
#define GAME_SAVE_DISK_PROMPT FMP_ADDR(0x10e62u)   /* "INSERT SAVE GAME DISK", game_main's own copy */
#define TURN_LANDING_PC       FMP_ADDR(0x102f0u)   /* the entries a case may stop at (sched_stop_at) */
#define TURN_DEPLOYMENT_PC    FMP_ADDR(0x10480u)
#define PLAY_TURN_PC          FMP_ADDR(0x105e2u)
#define TAKE_OFF_DECISION_PC  FMP_ADDR(0x10fb6u)
#define END_OF_GAME_PC        FMP_ADDR(0x25e88u)
#define HEX_MAP_BYTES         BOARD_HEXES          /* a byte per hex: the unit, pontoon and AI score maps */
#define HEX_FLAGS_BYTES       (BOARD_HEXES * HEX_FLAG_BYTES)
#define TURN_3_POINTS         5                    /* play_turn's base points: turn 3, turn 4, then every turn */
#define TURN_4_POINTS         10
#define TURN_POINTS           15
#define TAKE_OFF_DECISION_TURN 21
#define FIRST_PLAY_TURN       5                    /* the turn the loop below starts from after turn 4 */

/* a new game's view record per player (save_player_state's order): the panel at x 0xf0, VIEW_STATE_B / C -1,
 * PANEL_BUTTONS_ENABLED 0, VIEW_STATE_F 15, the view at (0, 0) */
static const uint16_t new_view_record[PLAYER_VIEW_RECORD / 2] = {0xf0, 0, 0, 0xffff, 0xffff, 0, 0, 0, 0xf, 0, 0, 0};

static uint32_t allocate(uint8_t *image, uint32_t pointer, uint32_t bytes)
{
    wr32(image + pointer, (uint32_t)gemdos_malloc(bytes));
    return be32(image + pointer);
}

static void play_turns_from(uint8_t *image, int16_t from);

/* the turns from `from` (1 landing, 2 deployment, 3 and 4 the first rounds, any other value the loop at the
 * saved TURN_NUMBER), 21's take-off decision ending the game when nobody stays, then end_of_game. A case's own
 * stop at a turn's entry, or at end_of_game's (GAME_OVER already set), returns before it (host only). game_main's d4
 * is then the end of its last player loop (`moveq #1,d4` up to NUM_PLAYERS: a new game's fill_player_unit_list, a
 * loaded one's count_unit_list), which turn_landing hands to the first landing overview (include/regs.h) */
static void play_turns(uint8_t *image, int16_t from)
{
    int16_t players = (int16_t)be16(image + NUM_PLAYERS);
    uint32_t loop_end = (uint32_t)(players >= 1 ? players + 1 : 1);
    KEEPING_REG(fmp_regs.d4, (fmp_regs.d4 = loop_end, play_turns_from(image, from)));   /* game_main's movem */
}

static void play_turns_from(uint8_t *image, int16_t from)
{
    switch (from) {
    case 1:
        wr16(image + TURN_NUMBER, 1);
        if (sched_stop_at(TURN_LANDING_PC))
            return;
        turn_landing(image);
        /* falls through */
    case 2:
        wr16(image + TURN_NUMBER, 2);
        if (sched_stop_at(TURN_DEPLOYMENT_PC))
            return;
        turn_deployment(image);
        /* falls through */
    case 3:
        wr16(image + TURN_NUMBER, 3);
        if (sched_stop_at(PLAY_TURN_PC))
            return;
        play_turn(image, TURN_3_POINTS);
        if ((int16_t)be16(image + TURN_NUMBER) >= LAST_TURN)
            break;
        /* falls through */
    case 4:
        wr16(image + TURN_NUMBER, 4);
        if (sched_stop_at(PLAY_TURN_PC))
            return;
        play_turn(image, TURN_4_POINTS);
        if ((int16_t)be16(image + TURN_NUMBER) >= LAST_TURN)
            break;
        wr16(image + TURN_NUMBER, FIRST_PLAY_TURN);
        /* falls through */
    default:
        do {
            if ((int16_t)be16(image + TURN_NUMBER) == TAKE_OFF_DECISION_TURN) {
                if (sched_stop_at(TAKE_OFF_DECISION_PC))
                    return;
                if (!turn21_take_off_decision(image))
                    break;
            }
            if (sched_stop_at(PLAY_TURN_PC))
                return;
            play_turn(image, TURN_POINTS);
            wr16(image + TURN_NUMBER, (uint16_t)(be16(image + TURN_NUMBER) + 1));
        } while ((int16_t)be16(image + TURN_NUMBER) <= LAST_TURN);
    }
    wr16(image + GAME_OVER, 1);
    if (sched_stop_at(END_OF_GAME_PC))
        return;
    end_of_game();
}

/* $10A6E: the panel's button rects placed, the view at (0, 0), the dissolve order and the tides drawn, the game
 * disk asked for, the sprites, sounds and dir.spr loaded; the save buffer, the board maps, the unit table (its
 * first record past unit 0), the path maps and each player's AI score map, unit list (cleared) and command list
 * allocated. The game state reset, the emblem bank allocated. A saved game: the save disk asked for until
 * save_or_load_dialog loads one, the hold counts recounted, the board set up, then the turns from the saved one. A
 * new game: the set-up screen, the game disk, the alliances; each player active with one astronef and a new view record, the unit table and lists,
 * the board and the ore set up, then the turns from 1. Never returns: end_of_game halts. */
void game_main(uint8_t *image)
{
    translate_rect_table((int16_t)be16(image + PANEL_X), (int16_t)be16(image + PANEL_Y), image + PANEL_BUTTONS, image + PANEL_BUTTONS_TEMPLATE);
    wr16(image + VIEW_ROW, 0);
    wr16(image + VIEW_COL, 0);
    init_dissolve_order();
    randomize_tides();
    prompt_game_disk();
    load_sprites();
    load_sounds();
    wr32(image + DIR_SPRITES, (uint32_t)load_file_at(image, GAME_DIR_SPR_NAME, 0));
    allocate(image, SAVE_BUFFER, SAVE_BUFFER_BYTES);
    allocate(image, UNIT_MAP_PTR, HEX_MAP_BYTES);
    allocate(image, HEX_FLAGS_PTR, HEX_FLAGS_BYTES);
    allocate(image, FIRE_ZONE_FLAGS_PTR, HEX_FLAGS_BYTES);
    allocate(image, PONTOON_MAP_PTR, HEX_MAP_BYTES);
    wr32(image + UNIT_FIRST_PTR, allocate(image, UNIT_TABLE_PTR, UNIT_TABLE_SAVE_BYTES) + UNIT_RECORD_BYTES);
    wr32(image + ZONE_OVERLAY_MAP_PTR, be32(image + FIRE_ZONE_FLAGS_PTR));
    alloc_path_maps();
    for (uint32_t player = 1; player <= MAX_PLAYERS; player++) {
        allocate(image, AI_HEX_SCORES + 4 * player, HEX_MAP_BYTES);
        crt_memset(image + allocate(image, PLAYER_UNIT_LISTS + 4 * player, UNIT_LIST_LEN), UNIT_LIST_LEN, 0);
        allocate(image, AI_COMMANDS + 4 * player, AI_COMMANDS_BYTES);
    }
    /* the original Supexec's its floppy copy check here ($10BB4..$10BF6) and clears the AI buffers' pointers on a
     * copy: removed, the reconstruction runs from any disk (the tests' original skips it too, oracle_patches.py) */
    reset_game_state();
    allocate(image, EMBLEM_SPRITES, EMBLEM_BANK_BYTES);
    int loading = be16(image + LOADING_SAVED_GAME) != 0;
    if (loading) {
        do {
            set_mouse_hidden(1);
            xbios_setpalette(image + GAME_PALETTE);
            xbios_vsync();
            copy_32000_bytes(screen_front, screen_back);
            show_message((const char *)(image + GAME_SAVE_DISK_PROMPT));
            swap_screens();
            set_mouse_hidden(0);
            wait_for_press();
        } while (save_or_load_dialog(0) < 0);
        wr16(image + CURRENT_PLAYER, 1);
        for (int16_t player = 1; player <= (int16_t)be16(image + NUM_PLAYERS); player++)
            wr16(image + PLAYER_HOLD_COUNTS + 2u * (uint32_t)player,
                 (uint16_t)count_unit_list(image + be32(image + PLAYER_UNIT_LISTS + 4u * (uint32_t)player)));
    } else {
        player_setup_screen();
        prompt_game_disk();
        init_alliances();
    }
    set_action_mode(0);
    if (loading) {
        init_player_bits();
        init_hex_flags();
        apply_tide_to_board();
        redraw_board();
        wr16(image + STATUS_PANEL_SHOWN, 1);
        play_turns(image, (int16_t)be16(image + TURN_NUMBER));
        return;
    }
    for (int16_t player = 1; player <= (int16_t)be16(image + NUM_PLAYERS); player++) {
        uint32_t word = 2u * (uint32_t)player;
        wr16(image + PLAYER_ACTIVE + word, 1);
        wr16(image + ASTRONEFS_OWNED + word, 1);
        wr16(image + OWNED_ASTRONEF_SLOTS + OWNED_SLOTS_STRIDE * (uint32_t)player, (uint16_t)player);
        uint32_t record = PLAYER_VIEW_STATE + PLAYER_VIEW_RECORD * (uint32_t)player;
        for (uint32_t i = 0; i < PLAYER_VIEW_RECORD / 2; i++)
            wr16(image + record + 2 * i, new_view_record[i]);
    }
    init_unit_table();
    for (int16_t player = 1; player <= (int16_t)be16(image + NUM_PLAYERS); player++)
        fill_player_unit_list(player);
    init_player_bits();
    init_hex_flags();
    apply_tide_to_board();
    place_initial_ore();
    redraw_board();
    wr16(image + STATUS_PANEL_SHOWN, 1);
    play_turns(image, 1);
}

#define OVERLAY_RECORD_BYTES  0x108                /* start_game's record: HEX_OVERLAY_BANK's one-tile bank */
#define OVERLAY_HEADER_LONG   4                    /* the bank's header: this long at +0, then two bytes */
#define OVERLAY_COUNT_AT      4                    /* ...1 (one tile, as draw_tile16_aligned reads it) */
#define OVERLAY_SIZE_AT       5                    /* ...0x20 */
#define OVERLAY_SIZE          0x20
#define OVERLAY_TILE_AT       6                    /* the tile itself, drawn by init_settings_record */
#define OVERLAY_TILE_COLOUR   10
#define GAME_MAIN_PC          FMP_ADDR(0x10a6eu)   /* main_menu's cases stop at game_main's entry */

/* $101BE: HEX_OVERLAY_BANK allocated and made a one-tile bank -- the long 4, the bytes 1 and 0x20, then the tile
 * init_settings_record draws (colour 10), the hex outline draw_terrain lays over the board while the overlay is on --
 * then the game. Never returns (game_main halts in end_of_game) */
void start_game(uint8_t *image)
{
    uint32_t bank = allocate(image, HEX_OVERLAY_BANK, OVERLAY_RECORD_BYTES);
    wr32(image + bank, OVERLAY_HEADER_LONG);
    image[bank + OVERLAY_COUNT_AT] = 1;
    image[bank + OVERLAY_SIZE_AT] = OVERLAY_SIZE;
    init_settings_record(LEGACY_WORD(image, bank + OVERLAY_TILE_AT), OVERLAY_TILE_COLOUR);
    if (sched_stop_at(GAME_MAIN_PC))
        return;
    game_main(image);
}

/* ---- main ($1013A) ---- */
#define ARROW_KEY_TABLE       FMP_ADDR(0x296ccu)   /* {bit, scancode} pairs: the arrow keys as a joystick */
#define INITIAL_SCREEN_FRONT  FMP_ADDR(0x2a948u)   /* long: the screen TOS showed at start (only written) */
#define PAK_SCREEN_BYTES      0x7e5e               /* main's full-screen buffer: a picture and its pak header */
#define CLIP_TOP_ROW          0
#define CLIP_BOTTOM_ROW       199
#define MAIN_MENU_PC          FMP_ADDR(0x1165au)   /* main's cases stop at the menu's entry */

/* $1013A main (fmp_main: C reserves the name): the text cursor hidden, the key click off (Supexec), the timer count
 * cleared and the arrow keys made the IKBD's bit table, the screens (TOS's front one kept), the IKBD driver in mode
 * 3, Timer C, the mouse cursor, the font's glyphs thinned; the full-screen buffer allocated, the board scrolls at 0,
 * the clip rows the whole screen, the frame sprites loaded, no saved game and no intro, then the main menu, for ever */
void fmp_main(uint8_t *image)
{
    hide_text_cursor();
    SUPEXEC_NATIVE(DISABLE_KEYCLICK_SV, disable_keyclick_sv);
    wr32(image + TIMER_C_COUNT, 0);
    wr32(image + KEY_BIT_TABLE, ARROW_KEY_TABLE);
    init_screens();
    wr32(image + INITIAL_SCREEN_FRONT, be32(image + SCREEN_FRONT_PTR));
    ikbd_install_mode3();
    install_timer_c();
    init_mouse_cursor();
    fixup_font_glyphs();
    wr32(image + PAK_SCREEN_BUFFER, (uint32_t)gemdos_malloc(PAK_SCREEN_BYTES));
    wr16(image + BOARD_SCROLL_Y, 0);
    wr16(image + BOARD_SCROLL_X, 0);
    set_clip_rows(CLIP_TOP_ROW, CLIP_BOTTOM_ROW);
    load_cadre();
    wr16(image + LOADING_SAVED_GAME, 0);
    wr16(image + INTRO_CHOSEN, 0);
    if (sched_stop_at(MAIN_MENU_PC))
        return;
    main_menu();
}
