/* scores module helpers, verified against the original by test/test_catalog.py (gen_scores.py). */
#include "machine.h"
#include "players.h"
#include "scores.h"
#include "units.h"
#include "gfx.h"
#include "cursor.h"
#include "text.h"
#include "screen.h"
#include "misc.h"
#include "sound.h"
#include "sched.h"
#include "frame.h"
#include "crt0.h"
#include "panels.h"
#include "menu.h"

/* $25A4E: 0 once the game is over */
int16_t score_count_ore(uint8_t *image, int16_t owner)
{
    if (be16(image + GAME_OVER))
        return 0;
    int16_t players = (int16_t)be16(image + NUM_PLAYERS), ore = 0;
    uint32_t table = be32(image + UNIT_TABLE_PTR);
    for (int16_t player = 1; player <= players; player++) {
        int16_t astronef = (int16_t)be16(image + PLAYER_ASTRONEF + 2u * (uint32_t)player);
        uint32_t record = table + ((uint32_t)(int32_t)astronef << UNIT_RECORD_SHIFT);
        if (image[record + UNIT_OWNER] == (uint16_t)owner)
            ore = (int16_t)(ore + be16(image + ORE_ABOARD + 2u * image[record + UNIT_SLOT]));
    }
    return ore;
}

static int16_t field(const uint8_t *image, uint32_t row, uint32_t offset)
{
    return (int16_t)be16(image + row + offset);
}

/* $25AAC: 1 when row a ranks below row b: by units + 2 x ore (in a word), then ore, then the tie-break */
uint32_t score_less(uint8_t *image, uint32_t a, uint32_t b)
{
    int16_t total_a = (int16_t)(field(image, a, SCORE_ORE) * 2 + field(image, a, SCORE_UNITS));
    int16_t total_b = (int16_t)(field(image, b, SCORE_ORE) * 2 + field(image, b, SCORE_UNITS));
    if (total_a != total_b)
        return total_a < total_b;
    if (field(image, a, SCORE_ORE) != field(image, b, SCORE_ORE))
        return field(image, a, SCORE_ORE) < field(image, b, SCORE_ORE);
    return field(image, a, SCORE_TIE) < field(image, b, SCORE_TIE);
}

/* $25B18: bubble passes over rows 1 .. num_players - 1 (row 0 unused) until score_less swaps none */
void sort_scores(uint8_t *image, uint32_t rows)
{
    int swapped;
    do {
        swapped = 0;
        int16_t players = (int16_t)be16(image + NUM_PLAYERS);
        uint32_t a = rows + SCORE_ROW_BYTES;
        for (int16_t i = 1; i < players; i++, a += SCORE_ROW_BYTES) {
            uint32_t b = a + SCORE_ROW_BYTES;
            if (!(uint16_t)score_less(image, a, b))
                continue;
            swapped = 1;
            for (int k = 0; k < SCORE_ROW_BYTES; k++) {
                uint8_t byte = image[a + (uint32_t)k];
                image[a + (uint32_t)k] = image[b + (uint32_t)k];
                image[b + (uint32_t)k] = byte;
            }
        }
    } while (swapped);
}

/* $259CE: for each astronef the owner holds, its hold list, its intact turrets and the hull itself; 0
 * once the game is over */
int16_t score_count_units(uint8_t *image, int16_t owner)
{
    if (be16(image + GAME_OVER))
        return 0;
    int16_t players = (int16_t)be16(image + NUM_PLAYERS), units = 0;
    uint32_t table = be32(image + UNIT_TABLE_PTR);
    for (int16_t player = 1; player <= players; player++) {
        int16_t astronef = (int16_t)be16(image + PLAYER_ASTRONEF + 2u * (uint32_t)player);
        uint32_t record = table + ((uint32_t)(int32_t)astronef << UNIT_RECORD_SHIFT);
        if (image[record + UNIT_OWNER] != (uint16_t)owner)
            continue;
        uint8_t slot = image[record + UNIT_SLOT];
        int16_t aboard = count_unit_list(image + be32(image + PLAYER_UNIT_LISTS + 4u * slot));
        units = (int16_t)(units + aboard + count_turrets_left(image, slot) + 1);
    }
    return units;
}

/* $25B7C: row p = {p, units (aboard held astronefs + already lifted off), ore (likewise), astronefs owned},
 * then sort_scores */
void compute_scores(uint8_t *image)
{
    int16_t players = (int16_t)be16(image + NUM_PLAYERS);
    uint32_t row = SCORE_ROWS + SCORE_ROW_BYTES;
    for (int16_t player = 1; player <= players; player++, row += SCORE_ROW_BYTES) {
        wr16(image + row, (uint16_t)player);
        int16_t units = score_count_units(image, player);
        wr16(image + row + SCORE_UNITS, (uint16_t)(be16(image + PLAYER_UNITS_ABOARD + 2u * (uint32_t)player) + units));
        int16_t ore = score_count_ore(image, player);
        wr16(image + row + SCORE_ORE, (uint16_t)(be16(image + PLAYER_ORE_ABOARD + 2u * (uint32_t)player) + ore));
        wr16(image + row + SCORE_TIE, be16(image + ASTRONEFS_OWNED + 2u * (uint32_t)player));
    }
    sort_scores(image, SCORE_ROWS);
}

/* $25C04: the score screen on a copy of the front: compute_scores' rows, best first, SCORE_ROW_STEP apart and
 * centred on SCORES_MIDDLE_Y, then the screens swapped */
void draw_scores(uint8_t *image)
{
    compute_scores(image);
    int16_t first_y = (int16_t)(SCORES_MIDDLE_Y - (int16_t)(((int16_t)be16(image + NUM_PLAYERS) - 2) * SCORE_ROW_STEP));
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    uint32_t row = SCORE_ROWS + SCORE_ROW_BYTES;
    for (int16_t rank = 1; rank <= (int16_t)be16(image + NUM_PLAYERS); rank++, row += SCORE_ROW_BYTES)
        draw_score_row(image, (int16_t)be16(image + row + SCORE_ROW_PLAYER), (int16_t)(first_y + (rank - 1) * SCORE_ROW_STEP),
                       (int16_t)be16(image + row + SCORE_ROW_UNITS), (int16_t)be16(image + row + SCORE_ROW_ORE));
    swap_screens();
}

/* end_of_game's own waits, each at the instruction re-reading its byte (scheduled-write sites): the fanfare's end,
 * then twice a button (or else a key) */
#define END_FANFARE_WAIT_PC  0x25f32u
#define END_PRESS_BUTTON_PC  0x25f46u
#define END_PRESS_KEY_PC     0x25f4cu
#define END_SCORES_BUTTON_PC 0x25f74u
#define END_SCORES_KEY_PC    0x25f7au

/* a button down, or else a key, each byte read at its site (the high byte of sched_poll16's word); 0 when the kit's
 * cap ran out */
static int press_waited(uint8_t *image, uint32_t button_pc, uint32_t key_pc)
{
    uint16_t buttons, key;
    while (sched_poll16(image, MOUSE_BUTTONS, button_pc, &buttons)) {
        if (buttons >> 8)
            return 1;
        if (!sched_poll16(image, LAST_KEY, key_pc, &key))
            return 0;
        if (key >> 8)
            return 1;
    }
    return 0;
}

/* $25F9E: "RESET YOUR COMPUTER" over the saved picture, then the original hangs for good (`bra.s *` at HALT_PC). On
 * target the C hangs too (after ringing HALT_PC, sched_target.c); on the host it returns there, where the harness stops the original (catalog `stop`), and
 * every caller returns at once after it -- the original never comes back. */
#ifndef FMP_TARGET
int g_game_halted;
#endif

void halt_reset_computer(uint8_t *image)
{
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
    show_message(image, RESET_MESSAGE);
    swap_screens();
#ifdef FMP_TARGET
    (void)sched_stop_at(FMP_ADDR(HALT_PC));      /* rings the hang's PC: test_splice's run ends there, as the original's */
    for (;;)
        ;
#else
    g_game_halted = 1;
#endif
}

/* $25E88: the end -- the game disk asked for, the scores computed, the fanfare (sfx_13) over the board, the trophy
 * picture (astrofin.spr) with "<winner> WINS !" over it, the fanfare waited out and played again; a press; the score
 * screen; a press; halt_reset_computer, which never returns */
void end_of_game(uint8_t *image)
{
    prompt_game_disk(image);
    compute_scores(image);
    sfx_13();
    draw_terrain(image, be32(image + MAP_CURRENT_PTR), (int16_t)be16(image + VIEW_COL), (int16_t)be16(image + VIEW_ROW), 1);
    load_file(image, END_PICTURE, be32(image + PAK_SCREEN_BUFFER));
    draw_sprite(image, 0, END_PICTURE_X, 0, be32(image + SCREEN_BACK_PTR), be32(image + PAK_SCREEN_BUFFER));
    copy_32000_bytes(image, be32(image + SCREEN_BACK_PTR), be32(image + PAK_SCREEN_BUFFER));
    FRAME_ARRAY(winner_text, WINNER_TEXT_BYTES);
    int16_t winner = (int16_t)be16(image + (SCORE_ROWS + SCORE_ROW_BYTES + SCORE_ROW_PLAYER));
    crt_strcpy((char *)(image + winner_text), (const char *)(image + (PLAYER_NAMES + (uint32_t)((int32_t)winner * PLAYER_NAME_BYTES))));
    crt_strcat((char *)(image + winner_text), (const char *)(image + WINS_SUFFIX));
    show_message_at(image, winner_text, WINNER_TEXT_Y);
    swap_screens();
    uint16_t playing;
    do
        if (!sched_poll16(image, SAMPLE_PLAYING, END_FANFARE_WAIT_PC, &playing))
            return;
    while (playing);
    sfx_13();
    if (!input_released_polled(image) || !press_waited(image, END_PRESS_BUTTON_PC, END_PRESS_KEY_PC))
        return;
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
    swap_screens();
    draw_scores(image);
    if (!input_released_polled(image) || !press_waited(image, END_SCORES_BUTTON_PC, END_SCORES_KEY_PC))
        return;
    halt_reset_computer(image);
}
