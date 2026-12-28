/* The shutter dialogs, the tide forecast and the disk prompts, native (batch 149): their rectangle tables pinned where
 * the original keeps them, astronef_chosen in world_state.c. Verified on target by atari/splice/test_splice.py
 * (gen_batch22 and the dialog batches). */
#include <stddef.h>

#include "machine.h"
#include "players.h"
#include "misc.h"
#include "tos.h"
#include "gfx.h"
#include "panels.h"
#include "text.h"
#include "ikbd.h"
#include "screen.h"
#include "menu.h"
#include "sprites.h"
#include "cursor.h"
#include "scores.h"
#include "board_view.h"
#include "sched.h"
#include "sound.h"
#include "fmp_at.h"

/* the take-off answers and the four players' slots under the shutter: find_rect_at tables, RECT_NONE ended */
FMP_AT(0x29c0a) const int16_t take_off_rects[TAKE_OFF_RECT_ENTRIES][RECT_ENTRY_WORDS] = {
    {0, 120, 160, 74, 114}, {1, 160, 200, 74, 114}, {RECT_NONE, 0, 0, 0, 0},
};
FMP_AT(0x29c28) const int16_t player_slot_rects[MAX_PLAYERS + 1][RECT_ENTRY_WORDS] = {
    {0, 128, 143, 86, 114}, {1, 144, 159, 86, 114}, {2, 160, 175, 86, 114}, {3, 176, 191, 86, 114}, {RECT_NONE, 0, 0, 0, 0},
};

/* $1C700: the player's weather layers that are not stuck (each shows one coming tide) */
int16_t count_weather_layers(int16_t player)
{
    const uint8_t *unit = unit_first;
    int16_t layers = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT)
        if (unit[UNIT_TYPE] == LAYER && unit[UNIT_OWNER] == (uint16_t)player && !(unit[UNIT_FLAGS] & FLAG_STUCK))
            layers++;
    return layers;
}

/* $1D238: 1 when GAME_DISK_FILE opens (closed again at once), else 0 */
int32_t game_disk_present(void)
{
    int16_t handle = (int16_t)gemdos_fopen(GAME_DISK_FILE, 0);
    if (handle < 0)
        return 0;
    gemdos_fclose(handle);
    return 1;
}

/* $1CC22: the slots' band, then each active computer player's slot in its colour */
void draw_computer_player_slots(void)
{
    fill_rect(SHUTTER_SLOTS_X0, SHUTTER_SLOTS_Y0, SHUTTER_SLOTS_X1, SHUTTER_SLOTS_Y1, SHUTTER_SLOTS_COLOUR);
    for (int16_t player = 1; player <= num_players; player++)
        if (player_active[player] && player_is_computer[player])
            fill_rect((int16_t)(((player - 1) << 4) + SHUTTER_SLOT_X), SHUTTER_SLOTS_Y0, (int16_t)((player << 4) + SHUTTER_SLOT_X), SHUTTER_SLOTS_Y1,
                      player_colours[player]);
}

/* $1CF1C: the slots' band; each astronef the current player owns gets its slot in its colour, "OK" in it once
 * chosen; then the shutter's frame */
void draw_owned_astronef_slots(void)
{
    uint16_t no_args[GPRINTF_LONG_ARG / 2];         /* the format reads none: an address to hand gprintf */
    fill_rect(SHUTTER_SLOTS_X0, SHUTTER_SLOTS_Y0, SHUTTER_SLOTS_X1, SHUTTER_SLOTS_Y1, SHUTTER_SLOTS_COLOUR);
    set_text_colours(SLOT_MARK_INK, SLOT_MARK_PAPER);
    for (int16_t player = 1; player <= num_players; player++) {
        if (unit_record_at(player_astronef[player])[UNIT_OWNER] != (uint16_t)current_player)
            continue;
        int16_t x = (int16_t)(((player - 1) << 4) + SHUTTER_SLOT_X);
        fill_rect(x, SHUTTER_SLOTS_Y0, (int16_t)((player << 4) + SHUTTER_SLOT_X), SHUTTER_SLOTS_Y1, player_colours[player]);
        if (astronef_chosen[player] == 1)
            gprintf(x, SLOT_MARK_Y, screen_back, SLOT_MARK_FORMAT, no_args);
    }
    draw_sprite_bottom(SHUTTER_FRAME, SHUTTER_SLOTS_X0, SHUTTER_SLOTS_Y0, screen_back, panel_frame_sprites);
}

/* $1C746: the band and the "+1".."+4" labels, then a cell per turn from `from`: blank past turn 25 or past
 * from + turns, else the tide_schedule's tide -- low or high water up to its line, or all water */
void draw_tide_forecast(int16_t turns, int16_t from)
{
    uint16_t no_args[GPRINTF_LONG_ARG / 2];         /* the format reads none: an address to hand gprintf */
    fill_rect(SHUTTER_SLOTS_X0, SHUTTER_SLOTS_Y0, SHUTTER_SLOTS_X1, SHUTTER_SLOTS_Y1, FORECAST_BAND_COLOUR);
    gprintf(FORECAST_X, FORECAST_LABEL_Y, screen_back, FORECAST_FORMAT, no_args);
    int16_t end = (int16_t)(turns + from);
    for (int16_t turn = from; turn < (int16_t)(from + FORECAST_TURNS); turn++) {
        int16_t x = (int16_t)(((int16_t)(turn - from) << 4) + FORECAST_X), x1 = (int16_t)(x + FORECAST_CELL);
        if (turn > FORECAST_LAST_TURN || turn >= end) {
            fill_rect(x, FORECAST_TOP, x1, FORECAST_BOTTOM, FORECAST_NONE);
            continue;
        }
        switch (tide_schedule[turn]) {
        case TIDE_LOW_VALUE:
            fill_rect(x, FORECAST_TOP, x1, FORECAST_LOW_LINE, FORECAST_SKY);
            fill_rect(x, FORECAST_LOW_LINE, x1, FORECAST_BOTTOM, FORECAST_WATER);
            break;
        case TIDE_HIGH_VALUE:
            fill_rect(x, FORECAST_TOP, x1, FORECAST_HIGH_LINE, FORECAST_SKY);
            fill_rect(x, FORECAST_HIGH_LINE, x1, FORECAST_BOTTOM, FORECAST_WATER);
            break;
        case TIDE_FLOOD_VALUE:
            fill_rect(x, FORECAST_TOP, x1, FORECAST_BOTTOM, FORECAST_WATER);
            break;
        default:
            break;
        }
    }
}

/* the shutter's two halves `offset` pixels open from the middle, then the screens swapped */
static void shutter_frame(int16_t offset)
{
    draw_sprite_bottom(0, (int16_t)(SHUTTER_LEFT_X - offset), SHUTTER_Y, screen_back, shutter_sprites);
    draw_sprite_bottom(1, (int16_t)(offset + SHUTTER_RIGHT_X), SHUTTER_Y, screen_back, shutter_sprites);
    swap_screens();
}

/* $1CBB6: one frame of the shutter opening over the computer players' slots (on the unpacked .PAK screen) */
void animate_shutter_players(int16_t offset)
{
    copy_32000_bytes(pak_screen_buffer, screen_back);
    draw_computer_player_slots();
    shutter_frame(offset);
}

/* $1D1CE: ...and over the owned astronefs' slots */
void animate_shutter_astronefs(int16_t offset)
{
    copy_32000_bytes(pak_screen_buffer, screen_back);
    draw_owned_astronef_slots();
    shutter_frame(offset);
}

/* $1D2D0: while game_disk_present answers `prompt_while` (1: the game disk is still in, 0: it is not), `text` as a
 * banner over a copy of the front screen until a press; the cursor hidden meanwhile */
void prompt_insert_disk(const char *text, int16_t prompt_while)
{
    set_mouse_hidden(1);
    while ((int16_t)game_disk_present() == prompt_while) {
        copy_32000_bytes(screen_front, screen_back);
        show_message(text);
        swap_screens();
        wait_for_press();
        swap_screens();
    }
    set_mouse_hidden(0);
}

#ifndef FMP_PINNED
/* `text` as a banner over a copy of the shown screen, on the other one, which is then shown: swap_screens takes it away */
void show_banner(const char *text)
{
    copy_32000_bytes(screen_front, screen_back);
    show_message(text);
    swap_screens();
}

/* 1 when the current drive is a hard disk's (C: or up): the game's files and the saves share its folder */
int on_hard_disk(void)
{
    return tos_dgetdrv() >= FIRST_HARD_DRIVE;
}
#endif

/* $1D274: until the game disk is out (the save disk in its place). The release asks nothing on a hard disk, where the
 * game's files never go away and the original asked for ever (README "Fixes of the original") */
void prompt_save_disk(void)
{
#ifndef FMP_PINNED
    if (on_hard_disk())
        return;
#endif
    prompt_insert_disk(SAVE_DISK_PROMPT, 1);
}

/* $1D29E: until the game disk is in; the release asks nothing on a hard disk, as above */
void prompt_game_disk(void)
{
#ifndef FMP_PINNED
    if (on_hard_disk())
        return;                                  /* every file was there at the start (src/desktop.c) */
#endif
    prompt_insert_disk(GAME_DISK_PROMPT, 0);
}

/* the tide forecast for the next turn over the saved screen, the shutter `offset` pixels open */
static void forecast_frame(int16_t layers, int16_t offset)
{
    copy_32000_bytes(pak_screen_buffer, screen_back);
    draw_tide_forecast(layers, (int16_t)(turn_number + 1));
    shutter_frame(offset);
}

/* a poll_select_input wait until a press or the turn timer's event; the press, or -1 when the kit's cap ran out */
static int16_t press_or_timer(void)
{
    uint16_t pressed;
    do
        if (!select_poll(&pressed))
            return -1;
    while (!pressed && !timer_event);
    return (int16_t)pressed;
}

/* $1C538: the tide forecast, when the player has weather layers (count_weather_layers) before the last turn: the
 * closed shutter over a copy of the screen until a press (or the timer), a left press opening it frame by frame
 * with the shutter sound, then the forecast with the shutter open until a release and a new press (or the timer);
 * then the board redrawn */
void tide_forecast_screen(void)
{
    set_mouse_hidden(1);
    xbios_vsync();
    copy_32000_bytes(screen_front, screen_back);
    copy_32000_bytes(screen_front, pak_screen_buffer);
    int16_t layers = count_weather_layers(current_player);
    if (layers && turn_number < FORECAST_LAST_TURN) {
        shutter_frame(0);
        int16_t pressed = press_or_timer();
        if (pressed < 0)
            return;
        if (pressed == SELECT_LEFT) {
            sfx_loop(SHUTTER_SFX);
            for (int16_t offset = 0; offset <= SHUTTER_OPEN; offset++)
                forecast_frame(layers, offset);
            stop_looping_sample();
        }
        forecast_frame(layers, SHUTTER_OPEN);
        uint16_t down;
        do
            if (!select_poll(&down))
                return;
        while (down);
        if (press_or_timer() < 0)
            return;
    }
    set_mouse_hidden(0);
    redraw_board();
}

/* a poll_select_input wait until a press; the press, or 0 when the kit's cap ran out */
static uint16_t wait_press(void)
{
    uint16_t pressed;
    do
        if (!select_poll(&pressed))
            return 0;
    while (!pressed);
    return pressed;
}

/* wait_select_released's poll_select_input wait; 0 when the kit's cap ran out */
static int wait_released(void)
{
    uint16_t pressed;
    do
        if (!select_poll(&pressed))
            return 0;
    while (pressed);
    return 1;
}

/* the player the alliance is offered to: F1-F4 down, or a left click on a player's slot (its rect's id + 1, so 0 on
 * none); -1 when the kit's cap ran out */
static int16_t alliance_choice(void)
{
    for (;;) {
        uint8_t key = last_key;
        if (key >= SLOT_KEY_FIRST && key < SLOT_KEY_FIRST + MAX_PLAYERS)
            return (int16_t)(key - SLOT_KEY_FIRST + 1);
        uint16_t pressed;
        if (!select_poll(&pressed))
            return -1;
        if (pressed == SELECT_LEFT)
            return (int16_t)(find_rect_at(mouse_x, mouse_y, player_slot_rects[0]) + 1);
    }
}

/* the shutter dialogs' opening (propose_alliance, choose_owned_astronef): the cursor shape kept in `*cursor` and the
 * shutter's put up, a copy of the screen saved, the closed shutter until a press -- a left press opening it frame by
 * frame (`frame`) with the shutter sound -- then the open frame until the release; 0 when the kit's cap ran out */
static int open_shutter_dialog(const uint16_t **cursor, void (*frame)(int16_t))
{
    *cursor = set_mouse_cursor_shape(CURSOR_SHAPE_KEEP, NULL);
    set_mouse_hidden(1);
    xbios_vsync();
    copy_32000_bytes(screen_front, screen_back);
    copy_32000_bytes(screen_front, pak_screen_buffer);
    set_mouse_cursor_shape(SHUTTER_CURSOR_SHAPE, NULL);
    set_mouse_hidden(0);
    shutter_frame(0);
    uint16_t pressed = wait_press();
    if (!pressed)
        return 0;
    if (pressed == SELECT_LEFT) {
        sfx_loop(SHUTTER_SFX);
        for (int16_t offset = 0; offset <= SHUTTER_OPEN; offset++)
            frame(offset);
        stop_looping_sample();
    }
    frame(SHUTTER_OPEN);
    return wait_released();
}

/* ...and their close: the cursor put back and shown, the board redrawn */
static void close_shutter_dialog(const uint16_t *cursor)
{
    set_mouse_cursor_shape(CURSOR_SHAPE_CUSTOM, cursor);
    set_mouse_hidden(0);
    redraw_board();
}

/* $1CCAE: an alliance offered to a computer player: the shutter over the players' slots (a left press opens it frame
 * by frame), a player chosen by F1-F4 or a click; an active computer one answers at random -- its side of the
 * alliance set one time in 32, and an "OK" over its slot half the time, held until a press or 200 VBLs. Then the
 * dialog closed. */
void propose_alliance(void)
{
    int16_t accepted = 0;
    const uint16_t *cursor;
    if (!open_shutter_dialog(&cursor, animate_shutter_players))
        return;
    int16_t player = alliance_choice();
    if (player < 0)
        return;
    if (player > 0 && player_active[player] && player_is_computer[player]) {
        alliance_matrix[player][current_player] = (xbios_random() & ALLIANCE_ODDS_MASK) ? 0 : 1;
        accepted = (xbios_random() & 1) ? player : 0;
    }
    if (accepted) {
        uint16_t no_args[GPRINTF_LONG_ARG / 2];
        set_mouse_hidden(1);
        xbios_vsync();
        set_text_colours(ALLIANCE_OK_INK, 0);
        gprintf((int16_t)(((accepted - 1) << 4) + SHUTTER_SLOT_X), ALLIANCE_OK_Y, screen_front, ALLIANCE_OK, no_args);
        set_mouse_hidden(0);
        if (!input_released_polled())
            return;
        for (int16_t vbl = 0; vbl < ALLIANCE_OK_VBLS && !mouse_buttons && !last_key; vbl++)
            xbios_vsync();
    }
    close_shutter_dialog(cursor);
}

/* $1D012: the player's astronefs chosen under the shutter (open_shutter_dialog) until a left click beside the slots:
 * F1-F4 or a left click on a slot marks that slot's astronef in astronef_chosen when the player owns it (the open
 * frame redrawn). 1 when one was chosen. */
int16_t choose_owned_astronef(void)
{
    const uint16_t *cursor;
    int16_t chosen = 0;
    if (!open_shutter_dialog(&cursor, animate_shutter_astronefs))
        return chosen;
    for (;;) {
        int16_t slot;
        uint8_t key = last_key;
        if (key >= SLOT_KEY_FIRST && key < SLOT_KEY_FIRST + MAX_PLAYERS) {
            slot = (int16_t)(key - SLOT_KEY_FIRST);
        } else {
            uint16_t pressed;
            if (!select_poll(&pressed))
                return chosen;
            if (pressed != SELECT_LEFT)
                continue;
            slot = find_rect_at(mouse_x, mouse_y, player_slot_rects[0]);
        }
        if (slot < 0)
            break;
        int16_t player = (int16_t)(slot + 1);
        if (unit_record_at(player_astronef[player])[UNIT_OWNER] == (uint16_t)current_player) {
            astronef_chosen[player] = 1;
            chosen = 1;
            animate_shutter_astronefs(SHUTTER_OPEN);
        }
    }
    close_shutter_dialog(cursor);
    return chosen;
}

/* the take-off question's frame over the saved screen: the question sprite, the box at `box_x` when `boxed`, the
 * shutter `offset` pixels open */
static void take_off_frame(int16_t boxed, int16_t box_x, int16_t offset)
{
    copy_32000_bytes(pak_screen_buffer, screen_back);
    draw_sprite_bottom(TAKE_OFF_SPRITE, SHUTTER_LEFT_X, SHUTTER_Y, screen_back, shutter_sprites);
    if (boxed)
        draw_rect(box_x, TAKE_OFF_BOX_Y0, (int16_t)(box_x + TAKE_OFF_BOX_W), TAKE_OFF_BOX_Y1, TAKE_OFF_BOX_COLOUR);
    shutter_frame(offset);
}

/* $1C8A6: the take-off question. A player owning more than one astronef picks them (choose_owned_astronef). Else
 * under the shutter (a left press opens it frame by frame) the two answers, take off (0) and stay (1): the
 * current one's box blinks until an answer is clicked twice running (a click on another moves to it; a release
 * re-arms); then the board redrawn, the cursor left hidden, and on "take off" every slot whose astronef the player
 * owns marked in astronef_chosen. Returns 1 for "take off", 0 for "stay". */
int16_t astronef_dialog(void)
{
    if (player_astronefs_owned[current_player] > 1)
        return choose_owned_astronef();
    int16_t choice = 0, blink = 0, picked = 0, asking = 1, armed;
    const uint16_t *cursor = set_mouse_cursor_shape(CURSOR_SHAPE_KEEP, NULL);
    set_mouse_hidden(1);
    xbios_vsync();
    xbios_vsync();
    copy_32000_bytes(screen_front, screen_back);
    copy_32000_bytes(screen_front, pak_screen_buffer);
    set_mouse_cursor_shape(SHUTTER_CURSOR_SHAPE, NULL);
    set_mouse_hidden(0);
    shutter_frame(0);
    uint16_t pressed = wait_press();
    if (!pressed)
        return 0;
    if (pressed == SELECT_LEFT)
        for (int16_t offset = 0; offset <= SHUTTER_OPEN; offset++)
            take_off_frame(1, TAKE_OFF_BOX_X, offset);
    if (!wait_released())
        return 0;
    armed = 1;
    while (asking) {
        if (!select_poll(&pressed))
            return 0;
        if (!pressed) {
            armed = 1;
        } else if (armed == 1) {
            int16_t answer = find_rect_at(mouse_x, mouse_y, take_off_rects[0]);
            if (answer >= 0) {
                if (answer == choice)
                    asking = 0;
                choice = answer;
                picked = 1;
                armed = 0;
            }
        }
        take_off_frame(!picked || blink, (int16_t)(choice * TAKE_OFF_BOX_STRIDE + TAKE_OFF_BOX_X), SHUTTER_OPEN);
        blink ^= 1;
    }
    set_mouse_hidden(0);
    set_mouse_cursor_shape(CURSOR_SHAPE_CUSTOM, cursor);
    redraw_board();
    set_mouse_hidden(1);
    if (!choice)
        for (int16_t slot = 1; slot <= num_players; slot++)
            if (unit_record_at(player_astronef[slot])[UNIT_OWNER] == (uint16_t)current_player)
                astronef_chosen[slot] = 1;
    return (int16_t)(1 - choice);
}

/* $1116E: a human player answers the take-off question (astronef_dialog); a computer never takes off early (0) */
int16_t ask_take_off(int16_t player)
{
    if (player_is_computer[player])
        return 0;
    return astronef_dialog();
}
