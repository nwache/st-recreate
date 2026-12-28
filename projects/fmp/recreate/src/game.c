/* The game's set-up, turn bookkeeping and main loop, native (batches 158, 159): the bookkeeping, the Timer C handler,
 * the hotkeys, the tides, the landing, deployment and take-off turns, game_main, start_game and main. Verified on
 * target by atari/splice/test_splice.py (gen_hex.py, gen_players.py, gen_batch5 and the turn batches). */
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
#include "ste.h"
#include "map_buffer.h"
#include "desktop.h"
#include "start_memory.h"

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
/* the game's palette, and the paused game's (zero in the program: Setpalette shows it black) */
FMP_AT(0x29062) const uint16_t game_palette[PALETTE_WORDS] = {
    0, 1911, 1365, 1092, 819, 546, 276, 295, 818, 545, 272, 1904, 1792, 5, 801, 528,
};
FMP_AT(0x295f4) uint16_t pause_palette[PALETTE_WORDS];
/* the arrow keys as the IKBD's joystick bits, {bit << 8 | scancode} words ended by 0 (main makes it key_bit_table) */
FMP_AT(0x296cc) const uint16_t arrow_key_table[ARROW_KEY_WORDS] = {0x0148, 0x0250, 0x044b, 0x084d, 0};
FMP_AT(0x2a948) uint8_t *initial_screen_front;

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
#ifndef FMP_PINNED
    if (computer_view_shown && quit_key(last_key))
        quit_requested = 1;                      /* the release's: play_round asks after the computer's turn */
#endif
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
    crt_memset((uint8_t *)deploy_by_hand, sizeof deploy_by_hand, 0);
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

/* $10F32: once per other active player, update_unit_stuck_flags -- in the pinned builds of `player` itself every
 * time (the original passes its own argument, not the loop's player); the release passes each other player (15) */
void update_others_stuck_flags(int16_t player)
{
    for (int16_t other = 1; other <= num_players; other++)
        if (player_active[other] && other != player)
#ifdef FMP_PINNED
            update_unit_stuck_flags(player);
#else
            update_unit_stuck_flags(other);   /* a fix (STATUS.md, "Known bugs fixed", 15): each other player's */
#endif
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

/* handle_hotkeys' waits for the key's release (last_key, which the IKBD interrupt writes), each at the instruction
 * re-reading it, and the easter egg's wait for a press */
#define SCORES_KEY_UP_WAIT_PC   0x14ddeu
#define PANEL_KEY_UP_WAIT_PC    0x14cfcu
#define OVERLAY_KEY_UP_WAIT_PC  0x14ceau
#define OVERVIEW_KEY_UP_WAIT_PC 0x14cd6u
#define LOOK_KEY_UP_WAIT_PC     0x14d16u
#define EGG_KEY_UP_WAIT_PC      0x14d98u
#define EGG_KEY_DOWN_WAIT_PC    0x14da0u
#define PAUSE_KEY_UP_WAIT_PC    0x14dccu

/* the pause key's easter egg: best.pak and the credit over it until the key is released and another pressed,
 * then the dimmed palette back and the board redrawn */
static void pause_easter_egg(void)
{
    uint16_t no_args[GPRINTF_LONG_ARG / 2];         /* the lines read none: an address to hand gprintf */
    show_pak_screen(EGG_PAK);
    gprintf(0, EGG_LINE_1_Y, screen_back, EGG_LINE_1, no_args);
    gprintf(0, EGG_LINE_2_Y, screen_back, EGG_LINE_2, no_args);
    swap_screens();
    if (!key_released_polled(EGG_KEY_UP_WAIT_PC))
        return;
    uint16_t key;
    do {
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&last_key), EGG_KEY_DOWN_WAIT_PC, &key))
            return;
    } while (!(key >> 8));                       /* last_key is the word's high byte */
    xbios_setpalette(pause_palette);
    redraw_board();
}

/* $14CB8: the turn loop's hotkeys -- R the scores, P pause (the timer stopped under a dimmed palette, or running
 * again; one pause in ten, with the game disk in, the easter egg), KEY_VIEW_* (G H B N) scroll the view a
 * hex, KEY_PANEL toggles the status panel, KEY_OVERLAY / KEY_OVERLAY_2 the hex overlay, KEY_OVERVIEW / _2 the
 * overview screen, KEY_LOOK a free look (the timer event set when it asks); in the release Undo or K ask to quit
 * (ask_quit), before the others; each then waits for the key's
 * release. 1 when the key was one that needs the board redrawn. It leaves d4 alone, so the overview's first redraw
 * flag is its caller's d4 (include/regs.h). */
int32_t handle_hotkeys(void)
{
#ifndef FMP_PINNED
    if (quit_key(last_key)) {                    /* the release's way out (src/desktop.c) */
        ask_quit();
        return 1;
    }
#endif
    switch (last_key) {
    case KEY_SCORES:
        draw_scores();
        key_released_polled(SCORES_KEY_UP_WAIT_PC);
        return 1;
    case KEY_PAUSE:
        if (timer_running) {
            xbios_setpalette(pause_palette);
            timer_running = 0;
            if ((int16_t)random16() % EGG_ODDS == 0 && (int16_t)game_disk_present())
                pause_easter_egg();
        } else {
            xbios_setpalette(game_palette);
            timer_running = 1;
        }
        key_released_polled(PAUSE_KEY_UP_WAIT_PC);
        return 0;
    case KEY_VIEW_UP:
        if (view_row > 0)
            view_row = (int16_t)(view_row - 1);
        return 1;
    case KEY_VIEW_LEFT:
        if (view_col > 0)
            view_col = (int16_t)(view_col - 1);
        return 1;
    case KEY_VIEW_RIGHT:
        if (view_col < VIEW_MAX_COL)
            view_col = (int16_t)(view_col + 1);
        return 1;
    case KEY_VIEW_DOWN:
        if (view_row < VIEW_MAX_ROW)
            view_row = (int16_t)(view_row + 1);
        return 1;
    case KEY_PANEL:
        status_panel_shown ^= 1;                 /* the original's bchg on the word's low byte */
        key_released_polled(PANEL_KEY_UP_WAIT_PC);
        return 0;
    case KEY_OVERLAY:
    case KEY_OVERLAY_2:
        hex_overlay_on ^= 1;
        key_released_polled(OVERLAY_KEY_UP_WAIT_PC);
        return 1;
    case KEY_OVERVIEW:
    case KEY_OVERVIEW_2:
        set_mouse_hidden(0);
        overview_screen();
        key_released_polled(OVERVIEW_KEY_UP_WAIT_PC);
        return 1;
    case KEY_LOOK:
        if (look_at_board())
            timer_event = 1;
        key_released_polled(LOOK_KEY_UP_WAIT_PC);
        return 0;
    }
    return 0;
}

/* $1028E: the board drawn with `map` (the tide's), "ROUND 00" over it, the tide sound (sfx_09 rising for a nonzero
 * `rising`, sfx_09_b falling), and the result dissolved in from the back screen */
void draw_tide_banner(int16_t rising, const uint8_t *map)
{
    int16_t col = view_col, row = view_row;
    draw_terrain(map, col, row, 1);
    draw_board_units(col, row);
    show_message(round_banner);
    if (rising)
        sfx_09();
    else
        sfx_09_b();
    dissolve_screen(screen_front, screen_back);
}

/* $10250: the tide's map made current (tide 0 normal, 1 low, else high), pontoons left unconnected dropped, then
 * the tide banner on it */
void apply_tide(int16_t rising)
{
    uint16_t now = (uint16_t)tide;
    map_current = now == TIDE_NORMAL ? map_normal : now == TIDE_LOW ? map_low : map_high;
    drop_unconnected_pontoons();
    draw_tide_banner(rising, map_current);
}

/* the player loops as the original's: current_player itself stepped from 1 while it is <= num_players (signed) */
#define FOR_EACH_LISTED_PLAYER  for (current_player = 1; current_player <= num_players; current_player++)

/* turn_landing's busy-wait on sample_playing before each player's turn (the original's re-read of it) */
#define LANDING_TURN_SAMPLE_WAIT_PC 0x1033eu
#define BOARD_SCROLL_PLAY           8         /* both board scroll offsets once the landing turn is over */

/* $102F0: the landing turn (turn 1): the round's banner and a click or 4 s, then for each player their intact turrets
 * counted (turrets_left) and, when active, after a release and the sound's end, their turn begun and a landing site
 * chosen: by hand (human_choose_landing) for a human, else drawn (computer_choose_landing) -- a computer whose
 * landing was cut short (-1) picks by hand and is marked to deploy by hand too (deploy_by_hand). The site is
 * recorded, its ore cleared, minimap_show_zones put back and the player's state saved. Then the board's scroll set,
 * the status panel put away and the board redrawn, current_player left on the last player. The site lives in the
 * original's d4, which the human picker's overview reads uncleared (include/regs.h): the last site, at first the
 * caller's d4. */
static void choose_landing_sites(void);

void turn_landing(void)
{
    KEEPING_REG(fmp_regs.d4, choose_landing_sites());   /* the original's move.l d4,-(sp) */
}

static void choose_landing_sites(void)
{
    show_round_banner();
    wait_click_or_4s();
    int16_t site = 0;
    FOR_EACH_LISTED_PLAYER {
        int16_t player = current_player;
        turrets_left[player] = count_turrets_left(player);
        if (!player_active[player])
            continue;
        if (!select_released_polled())
            return;
        uint16_t playing;
        do
            if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&sample_playing), LANDING_TURN_SAMPLE_WAIT_PC, &playing))
                return;
        while (playing);
        begin_player_turn(player);
        int16_t astronef_no = player_astronef[player];
        if (!player_is_computer[player]) {
            site = human_choose_landing(astronef_no, player_turrets[player]);
            reg_word(&fmp_regs.d4, site);
        } else {
            site = computer_choose_landing();
            reg_word(&fmp_regs.d4, site);
            if (site < 0) {
                site = human_choose_landing(astronef_no, player_turrets[player]);
                reg_word(&fmp_regs.d4, site);
                deploy_by_hand[player] = 1;
            }
        }
        player_landing_site[player] = site;
        clear_ore_in_zone(site);
        minimap_show_zones = 0;
        save_player_state(player);
    }
    board_scroll_y = BOARD_SCROLL_PLAY;
    board_scroll_x = BOARD_SCROLL_PLAY;
    status_panel_shown = 0;
    current_player = (int16_t)(current_player - 1);
    redraw_board();
}

/* $10480: the deployment turn: the round's banner, then each active player in turn -- its turn begun, its landing
 * site's zone overlay cleared -- deploys: by hand (human_deploy) for a human or a computer marked in deploy_by_hand,
 * else from its deployment file (computer_deploy, not animated), the board redrawn with the step sound and a click or
 * 4 s waited. Shots reset and the player's state saved after each; then the status panel put away and the board
 * redrawn, current_player left on the last player. */
void turn_deployment(void)
{
    show_round_banner();
    wait_click_or_4s();
    FOR_EACH_LISTED_PLAYER {
        int16_t player = current_player;
        if (!player_active[player])
            continue;
        if (!select_released_polled())
            return;
        begin_player_turn(player);
        int16_t site = player_landing_site[player];
        clear_zone_overlay(site);
        set_mouse_hidden(0);
        if (!player_is_computer[player] || deploy_by_hand[player] == 1) {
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
    current_player = (int16_t)(current_player - 1);
    status_panel_shown = 0;
    redraw_board();
}

#define TAKE_OFF_SLOT_LAST 5      /* turn21_take_off_decision walks the astronef slots 1..5, one past MAX_PLAYERS */

/* slot `slot`'s astronef and its chosen flag, as the original reads them: slot 5 is the word past each table --
 * deploy_by_hand[0] ($2ABBE) past player_astronef, timer_running ($2AE22) past astronef_chosen */
static int16_t astronef_of_slot(int16_t slot)
{
    return slot <= MAX_PLAYERS ? player_astronef[slot] : deploy_by_hand[0];
}

static int16_t slot_chosen(int16_t slot)
{
    return slot <= MAX_PLAYERS ? astronef_chosen[slot] : timer_running;
}

/* $10FB6: the turn-21 decision: astronef_chosen cleared, then each active player in turn (after a release, their turn
 * begun, the cursor shown) answers whether to take off now (ask_take_off). Then each that said yes, after a release
 * and their turn begun again, sees every chosen astronef slot whose astronef they own take off (the view centred on
 * it, the board redrawn, astronef_take_off), one astronef fewer owned each, inactive at none. The players still
 * active, current_player left on the last player. */
int16_t turn21_take_off_decision(void)
{
    int16_t answers[MAX_PLAYERS + 1];                 /* the original's frame words, 1..num_players */
    for (int16_t player = 1; player <= num_players; player++) {
        astronef_chosen[player] = 0;
        answers[player] = 0;
    }
    FOR_EACH_LISTED_PLAYER {
        int16_t player = current_player;
        if (!player_active[player])
            continue;
        if (!select_released_polled())
            return 0;
        begin_player_turn(player);
        set_mouse_hidden(0);
        answers[player] = ask_take_off(player);
        save_player_state(player);
    }
    FOR_EACH_LISTED_PLAYER {
        int16_t player = current_player;
        if (!player_active[player] || !answers[player])
            continue;
        if (!select_released_polled())
            return 0;
        begin_player_turn(player);
        set_mouse_hidden(0);
        for (int16_t slot = 1; slot <= TAKE_OFF_SLOT_LAST; slot++) {
            uint8_t *astronef = unit_record_at(astronef_of_slot(slot));
            if (astronef[UNIT_OWNER] != (uint16_t)current_player || !slot_chosen(slot))
                continue;
            center_view_on((int8_t)astronef[UNIT_COL], (int8_t)astronef[UNIT_ROW]);
            redraw_board();
            astronef_take_off(astronef);
            uint16_t owned = (uint16_t)(player_astronefs_owned[player] - 1);
            player_astronefs_owned[player] = (int16_t)owned;
            if (!owned)
                player_active[player] = 0;
        }
    }
    int16_t active = 0;
    FOR_EACH_LISTED_PLAYER
        if (player_active[current_player])
            active++;
    current_player = (int16_t)(current_player - 1);
    return active;
}

/* ---- start_game ($101BE) and game_main ($10A6E): the game, from its buffers to end_of_game ---- */
#define GAME_DIR_SPR_NAME     "dir.spr"            /* game_main's own copy, at $10E5A in TEXT */
#define GAME_SAVE_DISK_PROMPT "INSERT SAVE GAME DISK"   /* ...and its prompt's, at $10E62 */
#define TURN_LANDING_PC       0x102f0u   /* the entries a case may stop at (sched_stop_at) */
#define TURN_DEPLOYMENT_PC    0x10480u
#define PLAY_TURN_PC          0x105e2u
#define TAKE_OFF_DECISION_PC  0x10fb6u
#define END_OF_GAME_PC        0x25e88u
#define HEX_MAP_BYTES         BOARD_HEXES          /* a byte per hex: the unit, pontoon and AI score maps */
#define HEX_FLAGS_BYTES       (BOARD_HEXES * HEX_FLAG_BYTES)
#define TURN_3_POINTS         5                    /* play_turn's base points: turn 3, turn 4, then every turn */
#define TURN_4_POINTS         10
#define TURN_POINTS           15
#define TAKE_OFF_DECISION_TURN 21
#define FIRST_PLAY_TURN       5                    /* the turn the loop below starts from after turn 4 */

/* a new game's view record per player (save_player_state's order): the panel at x 0xf0, view_kinds / minimap_kinds
 * -1, panel_buttons_enabled 0, view_players 15, the view at (0, 0) */
static const uint16_t new_view_record[PLAYER_VIEW_RECORD / 2] = {0xf0, 0, 0, 0xffff, 0xffff, 0, 0, 0, 0xf, 0, 0, 0};

#ifndef FMP_PINNED
/* the start's memory (include/start_memory.h), handed out from its beginning */
extern uint8_t fmp_start_only[], fmp_start_only_end[];   /* atari/release/merge.py's marks */
static uint8_t *start_next;                      /* the first free byte; 0 while the menu still needs it all */

void start_memory_open(void)
{
    start_next = fmp_start_only;
}

uint8_t *start_memory(uint32_t bytes)
{
    uint8_t *block = start_next;
    bytes = (bytes + 1) & ~1u;                   /* the next block even: words at an odd address fault */
    if (!block || bytes > (uint32_t)(fmp_start_only_end - block))
        return 0;
    start_next = block + bytes;
    return block;
}
#endif

/* a block of `bytes` from Malloc, its address as the original keeps it (the release: from the start's memory while it
 * lasts). None is ever freed */
static uint8_t *allocate(uint32_t bytes)
{
#ifndef FMP_PINNED
    uint8_t *block = start_memory(bytes);
    if (block)
        return block;
#endif
    return (uint8_t *)(uintptr_t)(uint32_t)gemdos_malloc(bytes);
}

static void play_turns_from(int16_t from);

/* the turns from `from` (1 landing, 2 deployment, 3 and 4 the first rounds, any other value the loop at the
 * saved turn_number), 21's take-off decision ending the game when nobody stays, then end_of_game. A case's own
 * stop at a turn's entry, or at end_of_game's (game_over already set), rings there (sched_stop_at). game_main's d4
 * is then the end of its last player loop (`moveq #1,d4` up to num_players: a new game's fill_player_unit_list, a
 * loaded one's count_unit_list), which turn_landing hands to the first landing overview (include/regs.h) */
static void play_turns(int16_t from)
{
    int16_t players = num_players;
    uint32_t loop_end = (uint32_t)(players >= 1 ? players + 1 : 1);
    KEEPING_REG(fmp_regs.d4, (fmp_regs.d4 = loop_end, play_turns_from(from)));   /* game_main's movem */
}

static void play_turns_from(int16_t from)
{
    switch (from) {
    case 1:
        turn_number = 1;
        if (sched_stop_at(TURN_LANDING_PC))
            return;
        turn_landing();
        /* falls through */
    case 2:
        turn_number = 2;
        if (sched_stop_at(TURN_DEPLOYMENT_PC))
            return;
        turn_deployment();
        /* falls through */
    case 3:
        turn_number = 3;
        if (sched_stop_at(PLAY_TURN_PC))
            return;
        play_turn(TURN_3_POINTS);
        if (turn_number >= LAST_TURN)
            break;
        /* falls through */
    case 4:
        turn_number = 4;
        if (sched_stop_at(PLAY_TURN_PC))
            return;
        play_turn(TURN_4_POINTS);
        if (turn_number >= LAST_TURN)
            break;
        turn_number = FIRST_PLAY_TURN;
        /* falls through */
    default:
        do {
            if (turn_number == TAKE_OFF_DECISION_TURN) {
                if (sched_stop_at(TAKE_OFF_DECISION_PC))
                    return;
                if (!turn21_take_off_decision())
                    break;
            }
            if (sched_stop_at(PLAY_TURN_PC))
                return;
            play_turn(TURN_POINTS);
            turn_number = (int16_t)(turn_number + 1);
        } while (turn_number <= LAST_TURN);
    }
    game_over = 1;
    if (sched_stop_at(END_OF_GAME_PC))
        return;
    end_of_game();
}

/* $10A6E: the panel's button rects placed, the view at (0, 0), the dissolve order and the tides drawn, the game
 * disk asked for, the sprites, sounds and dir.spr loaded; the save buffer, the board maps, the unit table (its
 * first record past unit 0), the path maps and each player's AI score map, unit list (cleared) and command list
 * allocated. The game state reset, the emblem bank allocated. A saved game: the save disk asked for until
 * save_or_load_dialog loads one (the release: the one the menu already read), the hold counts recounted, the board set up, then the turns from the saved one. A
 * new game: the set-up screen, the game disk, the alliances; each player active with one astronef and a new view
 * record, the unit table and lists, the board and the ore set up, then the turns from 1. Never returns: end_of_game
 * halts (the release goes back to TOS). */
void game_main(void)
{
    translate_rect_table(panel_x, panel_y, (uint8_t *)panel_buttons, (const uint8_t *)panel_buttons_template);
    view_row = 0;
    view_col = 0;
    init_dissolve_order();
    randomize_tides();
    prompt_game_disk();
    load_sprites();
    load_sounds();
    dir_sprites = load_file(GAME_DIR_SPR_NAME, 0);
    save_buffer = allocate(SAVE_BUFFER_BYTES);
    unit_map = allocate(HEX_MAP_BYTES);
    hex_flags = (uint16_t *)allocate(HEX_FLAGS_BYTES);
    hex_flags_scratch = (uint16_t *)allocate(HEX_FLAGS_BYTES);
    pontoon_map = allocate(HEX_MAP_BYTES);
    unit_table = allocate(UNIT_TABLE_SAVE_BYTES);
    unit_first = unit_table + UNIT_RECORD_BYTES;
    zone_overlay_map = (uint8_t *)hex_flags_scratch;
#ifdef FMP_PINNED
    alloc_path_maps();                           /* the release's: below, once the set-up screen has freed its blocks */
#endif
    for (int player = 1; player <= MAX_PLAYERS; player++) {
        ai_hex_scores[player] = allocate(HEX_MAP_BYTES);
        player_unit_lists[player] = allocate(UNIT_LIST_LEN);
        crt_memset(player_unit_lists[player], UNIT_LIST_LEN, 0);
        ai_commands[player] = allocate(AI_COMMANDS_BYTES);
    }
    /* the original Supexec's its floppy copy check here ($10BB4..$10BF6) and clears the AI buffers' pointers on a
     * copy: removed, the reconstruction runs from any disk (the tests' original skips it too, oracle_patches.py) */
    reset_game_state();
    emblem_sprites = allocate(EMBLEM_BANK_BYTES);
    int loading = loading_saved_game != 0;
    if (loading) {
#ifdef FMP_PINNED
        do {
            set_mouse_hidden(1);
            xbios_setpalette(game_palette);
            xbios_vsync();
            copy_32000_bytes(screen_front, screen_back);
            show_message(GAME_SAVE_DISK_PROMPT);
            swap_screens();
            set_mouse_hidden(0);
            wait_for_press();
        } while (save_or_load_dialog(0) < 0);
#else
        restore_saved_game();                    /* chosen from the menu, where it can be cancelled (disk.c) */
#endif
        current_player = 1;
        for (int16_t player = 1; player <= num_players; player++)
            player_hold_counts[player] = count_unit_list(player_unit_lists[player]);
    } else {
        player_setup_screen();
        prompt_game_disk();
        init_alliances();
    }
#ifndef FMP_PINNED
    alloc_path_maps();
#endif
    set_action_mode(0);
    if (loading) {
        init_player_bits();
        init_hex_flags();
        apply_tide_to_board();
        redraw_board();
#ifdef FMP_MAP_SELFTEST
        map_selftest();                          /* the test build's. Not before restore_saved_game: it draws in */
        slide_selftest();                        /* pak_screen_buffer, which holds the chosen game until then */
#endif
        status_panel_shown = 1;
        play_turns(turn_number);
        return;
    }
    for (int16_t player = 1; player <= num_players; player++) {
        player_active[player] = 1;
        player_astronefs_owned[player] = 1;
        owned_astronef_slots[player][0] = player;
        for (int i = 0; i < PLAYER_VIEW_RECORD / 2; i++)
            wr16(player_view_state[player] + 2 * i, new_view_record[i]);
    }
    init_unit_table();
    for (int16_t player = 1; player <= num_players; player++)
        fill_player_unit_list(player);
    init_player_bits();
    init_hex_flags();
    apply_tide_to_board();
    place_initial_ore();
    redraw_board();
    status_panel_shown = 1;
    play_turns(1);
}

#define OVERLAY_RECORD_BYTES  0x108                /* start_game's record: hex_overlay_bank's one-tile bank */
#define OVERLAY_HEADER_LONG   4                    /* the bank's header: this long at +0, then two bytes */
#define OVERLAY_COUNT_AT      4                    /* ...1 (one tile, as draw_tile16_aligned reads it) */
#define OVERLAY_SIZE_AT       5                    /* ...0x20 */
#define OVERLAY_SIZE          0x20
#define OVERLAY_TILE_AT       6                    /* the tile itself, drawn by init_settings_record */
#define OVERLAY_TILE_COLOUR   10
#define GAME_MAIN_PC          0x10a6eu   /* main_menu's cases stop at game_main's entry */

/* $101BE: hex_overlay_bank allocated and made a one-tile bank -- the long 4, the bytes 1 and 0x20, then the tile
 * init_settings_record draws (colour 10), the hex outline draw_terrain lays over the board while the overlay is on --
 * then the game. Never returns (end_of_game) */
void start_game(void)
{
#ifndef FMP_PINNED
    start_memory_open();
#endif
    uint8_t *bank = hex_overlay_bank = allocate(OVERLAY_RECORD_BYTES);
    wr32(bank, OVERLAY_HEADER_LONG);
    bank[OVERLAY_COUNT_AT] = 1;
    bank[OVERLAY_SIZE_AT] = OVERLAY_SIZE;
    init_settings_record((int16_t *)(bank + OVERLAY_TILE_AT), OVERLAY_TILE_COLOUR);
    if (sched_stop_at(GAME_MAIN_PC))
        return;
    game_main();
}

/* ---- main ($1013A) ---- */
#define PAK_SCREEN_BYTES      0x7e5e               /* main's full-screen buffer: a picture and its pak header */
#define CLIP_TOP_ROW          0
#define CLIP_BOTTOM_ROW       199
#define MAIN_MENU_PC          0x1165au   /* main's cases stop at the menu's entry */

/* $1013A main (fmp_main: C reserves the name): the text cursor hidden, the key click off (Supexec), the timer count
 * cleared and the arrow keys made the IKBD's bit table, the screens (TOS's front one kept), the IKBD driver in mode
 * 3, Timer C, the mouse cursor, the font's glyphs thinned; the full-screen buffer allocated, the board scrolls at 0,
 * the clip rows the whole screen, the frame sprites loaded, no saved game and no intro, then the main menu, for ever */
void fmp_main(void)
{
#ifndef FMP_PINNED
    desktop_enter();                             /* the release's: the checks, the game's folder (src/desktop.c) */
#endif
#ifdef FMP_STE
    ste_detect();                                /* the release build's blitter and DMA sound (include/ste.h) */
#endif
    hide_text_cursor();
    SUPEXEC(DISABLE_KEYCLICK_SV, disable_keyclick_sv);
    timer_ticks = 0;
    key_bit_table = arrow_key_table;
    init_screens();
    initial_screen_front = screen_front;
    ikbd_install_mode3();
    install_timer_c();
    init_mouse_cursor();
    fixup_font_glyphs();
    pak_screen_buffer = allocate(PAK_SCREEN_BYTES);
    board_scroll_y = 0;
    board_scroll_x = 0;
    set_clip_rows(CLIP_TOP_ROW, CLIP_BOTTOM_ROW);
    load_cadre();
    loading_saved_game = 0;
    intro_chosen = 0;
    if (sched_stop_at(MAIN_MENU_PC))
        return;
    main_menu();
}
