/* dialogs module helpers, verified against the original by test/test_catalog.py (gen_players.py). */
#include "machine.h"
#include "players.h"
#include "misc.h"
#include "tos.h"
#include "gfx.h"
#include "panels.h"
#include "text.h"
#include "frame.h"
#include "screen.h"
#include "menu.h"
#include "sprites.h"
#include "cursor.h"
#include "scores.h"
#include "board_view.h"
#include "sched.h"
#include "sound.h"

/* $1C700: the player's weather layers that are not stuck (each shows one coming tide) */
int16_t count_weather_layers(uint8_t *image, int16_t player)
{
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    int16_t layers = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT)
        if (image[unit + UNIT_TYPE] == LAYER && image[unit + UNIT_OWNER] == (uint16_t)player
            && !(image[unit + UNIT_FLAGS] & FLAG_STUCK))
            layers++;
    return layers;
}

/* $1D238: 1 when GAME_DISK_FILE opens (closed again at once), else 0 */
int32_t game_disk_present(uint8_t *image)
{
    int16_t handle = (int16_t)gemdos_fopen(image, GAME_DISK_FILE, 0);
    if (handle < 0)
        return 0;
    gemdos_fclose(image, handle);
    return 1;
}

/* $1CC22: the slots' band, then each active computer player's slot in its colour */
void draw_computer_player_slots(uint8_t *image)
{
    fill_rect(image, SHUTTER_SLOTS_X0, SHUTTER_SLOTS_Y0, SHUTTER_SLOTS_X1, SHUTTER_SLOTS_Y1, SHUTTER_SLOTS_COLOUR);
    for (int16_t player = 1; player <= (int16_t)be16(image + NUM_PLAYERS); player++) {
        uint32_t word = 2u * (uint32_t)(int32_t)player;
        if (be16(image + PLAYER_ACTIVE + word) && be16(image + PLAYER_KIND + word))
            fill_rect(image, (int16_t)(((player - 1) << 4) + SHUTTER_SLOT_X), SHUTTER_SLOTS_Y0,
                      (int16_t)((player << 4) + SHUTTER_SLOT_X), SHUTTER_SLOTS_Y1, (int16_t)be16(image + PLAYER_COLOURS + word));
    }
}

/* $1CF1C: the slots' band; each astronef the current player owns gets its slot in its colour, "OK" in it once
 * chosen; then the shutter's frame */
void draw_owned_astronef_slots(uint8_t *image)
{
    FRAME_ARRAY(no_args, GPRINTF_LONG_ARG);         /* the format reads none: an address to hand gprintf */
    fill_rect(image, SHUTTER_SLOTS_X0, SHUTTER_SLOTS_Y0, SHUTTER_SLOTS_X1, SHUTTER_SLOTS_Y1, SHUTTER_SLOTS_COLOUR);
    set_text_colours(image, SLOT_MARK_INK, SLOT_MARK_PAPER);
    for (int16_t player = 1; player <= (int16_t)be16(image + NUM_PLAYERS); player++) {
        uint32_t word = 2u * (uint32_t)(int32_t)player;
        uint32_t astronef = be32(image + UNIT_TABLE_PTR) + (uint32_t)((int32_t)(int16_t)be16(image + PLAYER_ASTRONEF + word) << UNIT_RECORD_SHIFT);
        if (image[astronef + UNIT_OWNER] != (uint16_t)be16(image + CURRENT_PLAYER))
            continue;
        int16_t x = (int16_t)(((player - 1) << 4) + SHUTTER_SLOT_X);
        fill_rect(image, x, SHUTTER_SLOTS_Y0, (int16_t)((player << 4) + SHUTTER_SLOT_X), SHUTTER_SLOTS_Y1,
                  (int16_t)be16(image + PLAYER_COLOURS + word));
        if (be16(image + ASTRONEF_CHOSEN + word) == 1)
            gprintf(image, x, SLOT_MARK_Y, be32(image + SCREEN_BACK_PTR), SLOT_MARK_FORMAT, no_args);
    }
    draw_sprite_bottom(image, SHUTTER_FRAME, SHUTTER_SLOTS_X0, SHUTTER_SLOTS_Y0, be32(image + SCREEN_BACK_PTR),
                       be32(image + PANEL_FRAME_SPRITES));
}

/* $1C746: the band and the "+1".."+4" labels, then a cell per turn from `from`: blank past turn 25 or past
 * from + turns, else the tide_schedule's tide -- low or high water up to its line, or all water */
void draw_tide_forecast(uint8_t *image, int16_t turns, int16_t from)
{
    FRAME_ARRAY(no_args, GPRINTF_LONG_ARG);         /* the format reads none: an address to hand gprintf */
    fill_rect(image, SHUTTER_SLOTS_X0, SHUTTER_SLOTS_Y0, SHUTTER_SLOTS_X1, SHUTTER_SLOTS_Y1, FORECAST_BAND_COLOUR);
    gprintf(image, FORECAST_X, FORECAST_LABEL_Y, be32(image + SCREEN_BACK_PTR), FORECAST_FORMAT, no_args);
    int16_t end = (int16_t)(turns + from);
    for (int16_t turn = from; turn < (int16_t)(from + FORECAST_TURNS); turn++) {
        int16_t x = (int16_t)(((int16_t)(turn - from) << 4) + FORECAST_X), x1 = (int16_t)(x + FORECAST_CELL);
        if (turn > FORECAST_LAST_TURN || turn >= end) {
            fill_rect(image, x, FORECAST_TOP, x1, FORECAST_BOTTOM, FORECAST_NONE);
            continue;
        }
        switch (image[TIDE_SCHEDULE + (uint32_t)(int32_t)turn]) {
        case TIDE_LOW_VALUE:
            fill_rect(image, x, FORECAST_TOP, x1, FORECAST_LOW_LINE, FORECAST_SKY);
            fill_rect(image, x, FORECAST_LOW_LINE, x1, FORECAST_BOTTOM, FORECAST_WATER);
            break;
        case TIDE_HIGH_VALUE:
            fill_rect(image, x, FORECAST_TOP, x1, FORECAST_HIGH_LINE, FORECAST_SKY);
            fill_rect(image, x, FORECAST_HIGH_LINE, x1, FORECAST_BOTTOM, FORECAST_WATER);
            break;
        case TIDE_FLOOD_VALUE:
            fill_rect(image, x, FORECAST_TOP, x1, FORECAST_BOTTOM, FORECAST_WATER);
            break;
        default:
            break;
        }
    }
}

/* the shutter's two halves `offset` pixels open from the middle, then the screens swapped */
static void shutter_frame(uint8_t *image, int16_t offset)
{
    draw_sprite_bottom(image, 0, (int16_t)(SHUTTER_LEFT_X - offset), SHUTTER_Y, be32(image + SCREEN_BACK_PTR), be32(image + SHUTTER_SPRITES));
    draw_sprite_bottom(image, 1, (int16_t)(offset + SHUTTER_RIGHT_X), SHUTTER_Y, be32(image + SCREEN_BACK_PTR), be32(image + SHUTTER_SPRITES));
    swap_screens(image);
}

/* $1CBB6: one frame of the shutter opening over the computer players' slots (on the unpacked .PAK screen) */
void animate_shutter_players(uint8_t *image, int16_t offset)
{
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
    draw_computer_player_slots(image);
    shutter_frame(image, offset);
}

/* $1D1CE: ...and over the owned astronefs' slots */
void animate_shutter_astronefs(uint8_t *image, int16_t offset)
{
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
    draw_owned_astronef_slots(image);
    shutter_frame(image, offset);
}

/* $1D2D0: while game_disk_present answers `prompt_while` (1: the game disk is still in, 0: it is not), `text` as a
 * banner over a copy of the front screen until a press; the cursor hidden meanwhile */
void prompt_insert_disk(uint8_t *image, uint32_t text, int16_t prompt_while)
{
    set_mouse_hidden(image, 1);
    while ((int16_t)game_disk_present(image) == prompt_while) {
        copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
        show_message(image, text);
        swap_screens(image);
        wait_for_press(image);
        swap_screens(image);
    }
    set_mouse_hidden(image, 0);
}

/* $1D274: until the game disk is out (the save disk in its place) */
void prompt_save_disk(uint8_t *image)
{
    prompt_insert_disk(image, SAVE_DISK_PROMPT, 1);
}

/* $1D29E: until the game disk is in */
void prompt_game_disk(uint8_t *image)
{
    prompt_insert_disk(image, GAME_DISK_PROMPT, 0);
}

/* the tide forecast for the next turn over the saved screen, the shutter `offset` pixels open */
static void forecast_frame(uint8_t *image, int16_t layers, int16_t offset)
{
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
    draw_tide_forecast(image, layers, (int16_t)(be16(image + TURN_NUMBER) + 1));
    shutter_frame(image, offset);
}

/* a poll_select_input wait until a press or the turn timer's event; the press, or -1 when the kit's cap ran out */
static int16_t press_or_timer(uint8_t *image)
{
    uint16_t pressed;
    do
        if (!select_poll(image, &pressed))
            return -1;
    while (!pressed && !be16(image + TIMER_EVENT));
    return (int16_t)pressed;
}

/* $1C538: the tide forecast, when the player has weather layers (count_weather_layers) before the last turn: the
 * closed shutter over a copy of the screen until a press (or the timer), a right press opening it frame by frame
 * with the shutter sound, then the forecast with the shutter open until a release and a new press (or the timer);
 * then the board redrawn */
void tide_forecast_screen(uint8_t *image)
{
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + PAK_SCREEN_BUFFER));
    int16_t layers = count_weather_layers(image, (int16_t)be16(image + CURRENT_PLAYER));
    if (layers && (int16_t)be16(image + TURN_NUMBER) < FORECAST_LAST_TURN) {
        shutter_frame(image, 0);
        int16_t pressed = press_or_timer(image);
        if (pressed < 0)
            return;
        if (pressed == SELECT_RIGHT) {
            sfx_loop(image, SHUTTER_SFX);
            for (int16_t offset = 0; offset <= SHUTTER_OPEN; offset++)
                forecast_frame(image, layers, offset);
            stop_looping_sample(image);
        }
        forecast_frame(image, layers, SHUTTER_OPEN);
        uint16_t down;
        do
            if (!select_poll(image, &down))
                return;
        while (down);
        if (press_or_timer(image) < 0)
            return;
    }
    set_mouse_hidden(image, 0);
    redraw_board(image);
}

/* a poll_select_input wait until a press; the press, or 0 when the kit's cap ran out */
static uint16_t wait_press(uint8_t *image)
{
    uint16_t pressed;
    do
        if (!select_poll(image, &pressed))
            return 0;
    while (!pressed);
    return pressed;
}

/* wait_select_released's poll_select_input wait; 0 when the kit's cap ran out */
static int wait_released(uint8_t *image)
{
    uint16_t pressed;
    do
        if (!select_poll(image, &pressed))
            return 0;
    while (pressed);
    return 1;
}

/* the player the alliance is offered to: F1-F4 down, or a right click on a player's slot (its rect's id + 1, so 0 on
 * none); -1 when the kit's cap ran out */
static int16_t alliance_choice(uint8_t *image)
{
    for (;;) {
        uint8_t key = image[LAST_KEY];
        if (key >= SLOT_KEY_FIRST && key < SLOT_KEY_FIRST + MAX_PLAYERS)
            return (int16_t)(key - SLOT_KEY_FIRST + 1);
        uint16_t pressed;
        if (!select_poll(image, &pressed))
            return -1;
        if (pressed == SELECT_RIGHT)
            return (int16_t)(find_rect_at(image, (int16_t)be16(image + MOUSE_X), (int16_t)be16(image + MOUSE_Y), PLAYER_SLOT_RECTS) + 1);
    }
}

/* the shutter dialogs' opening (propose_alliance, choose_owned_astronef): the cursor shape kept in `*cursor` and the
 * shutter's put up, a copy of the screen saved, the closed shutter until a press -- a right press opening it frame by
 * frame (`frame`) with the shutter sound -- then the open frame until the release; 0 when the kit's cap ran out */
static int open_shutter_dialog(uint8_t *image, uint32_t *cursor, void (*frame)(uint8_t *, int16_t))
{
    *cursor = set_mouse_cursor_shape(image, CURSOR_SHAPE_KEEP, 0);
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + PAK_SCREEN_BUFFER));
    set_mouse_cursor_shape(image, SHUTTER_CURSOR_SHAPE, 0);
    set_mouse_hidden(image, 0);
    shutter_frame(image, 0);
    uint16_t pressed = wait_press(image);
    if (!pressed)
        return 0;
    if (pressed == SELECT_RIGHT) {
        sfx_loop(image, SHUTTER_SFX);
        for (int16_t offset = 0; offset <= SHUTTER_OPEN; offset++)
            frame(image, offset);
        stop_looping_sample(image);
    }
    frame(image, SHUTTER_OPEN);
    return wait_released(image);
}

/* ...and their close: the cursor put back and shown, the board redrawn */
static void close_shutter_dialog(uint8_t *image, uint32_t cursor)
{
    set_mouse_cursor_shape(image, CURSOR_SHAPE_CUSTOM, cursor);
    set_mouse_hidden(image, 0);
    redraw_board(image);
}

/* $1CCAE: an alliance offered to a computer player: the shutter over the players' slots (a right press opens it frame
 * by frame), a player chosen by F1-F4 or a click; an active computer one answers at random -- its side of the
 * alliance set one time in 32, and an "OK" over its slot half the time, held until a press or 200 VBLs. Then the
 * dialog closed. */
void propose_alliance(uint8_t *image)
{
    int16_t accepted = 0;
    uint32_t cursor;
    if (!open_shutter_dialog(image, &cursor, animate_shutter_players))
        return;
    int16_t player = alliance_choice(image);
    if (player < 0)
        return;
    uint32_t word = 2u * (uint32_t)player;
    if (player > 0 && be16(image + PLAYER_ACTIVE + word) && be16(image + PLAYER_KIND + word)) {
        uint32_t side = ALLIANCE_MATRIX + (uint32_t)player * ALLIANCE_ROW_BYTES + (uint32_t)((int32_t)(int16_t)be16(image + CURRENT_PLAYER) * 2);
        wr16(image + side, (xbios_random(image) & ALLIANCE_ODDS_MASK) ? 0 : 1);
        accepted = (xbios_random(image) & 1) ? player : 0;
    }
    if (accepted) {
        FRAME_ARRAY(no_args, GPRINTF_LONG_ARG);
        set_mouse_hidden(image, 1);
        xbios_vsync(image);
        set_text_colours(image, ALLIANCE_OK_INK, 0);
        gprintf(image, (int16_t)(((accepted - 1) << 4) + SHUTTER_SLOT_X), ALLIANCE_OK_Y, be32(image + SCREEN_FRONT_PTR), ALLIANCE_OK,
                no_args);
        set_mouse_hidden(image, 0);
        if (!input_released_polled(image))
            return;
        for (int16_t vbl = 0; vbl < ALLIANCE_OK_VBLS && !image[MOUSE_BUTTONS] && !image[LAST_KEY]; vbl++)
            xbios_vsync(image);
    }
    close_shutter_dialog(image, cursor);
}

/* $1D012: the player's astronefs chosen under the shutter (open_shutter_dialog) until a right click beside the slots:
 * F1-F4 or a right click on a slot marks that slot's astronef in ASTRONEF_CHOSEN when the player owns it (the open
 * frame redrawn). 1 when one was chosen. */
int16_t choose_owned_astronef(uint8_t *image)
{
    uint32_t cursor;
    int16_t chosen = 0;
    if (!open_shutter_dialog(image, &cursor, animate_shutter_astronefs))
        return chosen;
    for (;;) {
        int16_t slot;
        uint8_t key = image[LAST_KEY];
        if (key >= SLOT_KEY_FIRST && key < SLOT_KEY_FIRST + MAX_PLAYERS) {
            slot = (int16_t)(key - SLOT_KEY_FIRST);
        } else {
            uint16_t pressed;
            if (!select_poll(image, &pressed))
                return chosen;
            if (pressed != SELECT_RIGHT)
                continue;
            slot = find_rect_at(image, (int16_t)be16(image + MOUSE_X), (int16_t)be16(image + MOUSE_Y), PLAYER_SLOT_RECTS);
        }
        if (slot < 0)
            break;
        int16_t player = (int16_t)(slot + 1);
        uint32_t astronef = unit_record(image, (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)player * 2))));
        if (image[astronef + UNIT_OWNER] == (uint16_t)be16(image + CURRENT_PLAYER)) {
            wr16(image + (ASTRONEF_CHOSEN + (uint32_t)((int32_t)player * 2)), 1);
            chosen = 1;
            animate_shutter_astronefs(image, SHUTTER_OPEN);
        }
    }
    close_shutter_dialog(image, cursor);
    return chosen;
}

/* the take-off question's frame over the saved screen: the question sprite, the box at `box_x` when `boxed`, the
 * shutter `offset` pixels open */
static void take_off_frame(uint8_t *image, int16_t boxed, int16_t box_x, int16_t offset)
{
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
    draw_sprite_bottom(image, TAKE_OFF_SPRITE, SHUTTER_LEFT_X, SHUTTER_Y, be32(image + SCREEN_BACK_PTR), be32(image + SHUTTER_SPRITES));
    if (boxed)
        draw_rect(image, box_x, TAKE_OFF_BOX_Y0, (int16_t)(box_x + TAKE_OFF_BOX_W), TAKE_OFF_BOX_Y1, TAKE_OFF_BOX_COLOUR);
    shutter_frame(image, offset);
}

/* $1C8A6: the take-off question. A player owning more than one astronef picks them (choose_owned_astronef). Else
 * under the shutter (a right press opens it frame by frame) the two answers, take off (0) and stay (1): the
 * current one's box blinks until an answer is clicked twice running (a click on another moves to it; a release
 * re-arms); then the board redrawn, the cursor left hidden, and on "take off" every slot whose astronef the player
 * owns marked in ASTRONEF_CHOSEN. Returns 1 for "take off", 0 for "stay". */
int16_t astronef_dialog(uint8_t *image)
{
    int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
    if ((int16_t)be16(image + (ASTRONEFS_OWNED + (uint32_t)((int32_t)player * 2))) > 1)
        return choose_owned_astronef(image);
    int16_t choice = 0, blink = 0, picked = 0, asking = 1, armed;
    uint32_t cursor = set_mouse_cursor_shape(image, CURSOR_SHAPE_KEEP, 0);
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    xbios_vsync(image);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + PAK_SCREEN_BUFFER));
    set_mouse_cursor_shape(image, SHUTTER_CURSOR_SHAPE, 0);
    set_mouse_hidden(image, 0);
    shutter_frame(image, 0);
    uint16_t pressed = wait_press(image);
    if (!pressed)
        return 0;
    if (pressed == SELECT_RIGHT)
        for (int16_t offset = 0; offset <= SHUTTER_OPEN; offset++)
            take_off_frame(image, 1, TAKE_OFF_BOX_X, offset);
    if (!wait_released(image))
        return 0;
    armed = 1;
    while (asking) {
        if (!select_poll(image, &pressed))
            return 0;
        if (!pressed) {
            armed = 1;
        } else if (armed == 1) {
            int16_t answer = find_rect_at(image, (int16_t)be16(image + MOUSE_X), (int16_t)be16(image + MOUSE_Y), TAKE_OFF_RECTS);
            if (answer >= 0) {
                if (answer == choice)
                    asking = 0;
                choice = answer;
                picked = 1;
                armed = 0;
            }
        }
        take_off_frame(image, !picked || blink, (int16_t)(choice * TAKE_OFF_BOX_STRIDE + TAKE_OFF_BOX_X), SHUTTER_OPEN);
        blink ^= 1;
    }
    set_mouse_hidden(image, 0);
    set_mouse_cursor_shape(image, CURSOR_SHAPE_CUSTOM, cursor);
    redraw_board(image);
    set_mouse_hidden(image, 1);
    if (!choice)
        for (int16_t slot = 1; slot <= (int16_t)be16(image + NUM_PLAYERS); slot++) {
            uint32_t astronef = unit_record(image, (int16_t)be16(image + (PLAYER_ASTRONEF + (uint32_t)((int32_t)slot * 2))));
            if (image[astronef + UNIT_OWNER] == (uint16_t)be16(image + CURRENT_PLAYER))
                wr16(image + (ASTRONEF_CHOSEN + (uint32_t)((int32_t)slot * 2)), 1);
        }
    return (int16_t)(1 - choice);
}

/* $1116E: a human player answers the take-off question (astronef_dialog); a computer never takes off early (0) */
int16_t ask_take_off(uint8_t *image, int16_t player)
{
    if (be16(image + (PLAYER_KIND + (uint32_t)((int32_t)player * 2))))
        return 0;
    return astronef_dialog(image);
}
