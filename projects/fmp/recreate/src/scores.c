/* scores module: the end-of-game score table and the end itself, verified against the original on the target (make
 * test; gen_scores.py and the end batches). Native (batch 142): the score rows are defined here, pinned
 * (include/fmp_at.h); the player counts are world_state.c's. A unit is 1 point, an ore 2, aboard the astronefs. */
#include "machine.h"
#include "fmp_at.h"
#include "players.h"
#include "scores.h"
#include "units.h"
#include "gfx.h"
#include "cursor.h"
#include "ikbd.h"
#include "text.h"
#include "screen.h"
#include "misc.h"
#include "sound.h"
#include "sched.h"
#include "crt0.h"
#include "panels.h"
#include "menu.h"
#include "tos.h"

FMP_AT(0x2bb20) int16_t score_rows[MAX_PLAYERS + 1][SCORE_ROW_WORDS];

/* player `player`'s astronef record: the astronefs score for whoever holds them */
static const uint8_t *astronef_of(int16_t player)
{
    return unit_record_at(player_astronef[player]);
}

/* $25A4E: 0 once the game is over */
int16_t score_count_ore(int16_t owner)
{
    if (game_over)
        return 0;
    int16_t ore = 0;
    for (int16_t player = 1; player <= num_players; player++) {
        const uint8_t *record = astronef_of(player);
        if (record[UNIT_OWNER] == (uint16_t)owner)
            ore = (int16_t)(ore + ore_aboard[record[UNIT_SLOT]]);
    }
    return ore;
}

/* $25AAC: 1 when row a ranks below row b: by units + 2 x ore (in a word), then ore, then the tie-break */
uint32_t score_less(const int16_t *a, const int16_t *b)
{
    int16_t total_a = (int16_t)(a[SCORE_ORE_WORD] * 2 + a[SCORE_UNITS_WORD]);
    int16_t total_b = (int16_t)(b[SCORE_ORE_WORD] * 2 + b[SCORE_UNITS_WORD]);
    if (total_a != total_b)
        return total_a < total_b;
    if (a[SCORE_ORE_WORD] != b[SCORE_ORE_WORD])
        return a[SCORE_ORE_WORD] < b[SCORE_ORE_WORD];
    return a[SCORE_TIE_WORD] < b[SCORE_TIE_WORD];
}

/* $25B18: bubble passes over rows 1 .. num_players - 1 (row 0 unused) until score_less swaps none */
void sort_scores(int16_t *rows)
{
    int swapped;
    do {
        swapped = 0;
        int16_t players = num_players;
        int16_t *a = rows + SCORE_ROW_WORDS;
        for (int16_t i = 1; i < players; i++, a += SCORE_ROW_WORDS) {
            int16_t *b = a + SCORE_ROW_WORDS;
            if (!(uint16_t)score_less(a, b))
                continue;
            swapped = 1;
            for (int k = 0; k < SCORE_ROW_WORDS; k++) {
                int16_t word = a[k];
                a[k] = b[k];
                b[k] = word;
            }
        }
    } while (swapped);
}

/* $259CE: for each astronef the owner holds, its hold list, its intact turrets and the hull itself; 0 once the game is
 * over */
int16_t score_count_units(int16_t owner)
{
    if (game_over)
        return 0;
    int16_t units = 0;
    for (int16_t player = 1; player <= num_players; player++) {
        const uint8_t *record = astronef_of(player);
        if (record[UNIT_OWNER] != (uint16_t)owner)
            continue;
        uint8_t slot = record[UNIT_SLOT];
        int16_t aboard = count_unit_list(player_unit_lists[slot]);
        units = (int16_t)(units + aboard + count_turrets_left(LEGACY_IMAGE, slot) + 1);
    }
    return units;
}

/* $25B7C: row p = {p, units (aboard held astronefs + already lifted off), ore (likewise), astronefs owned}, then
 * sort_scores */
void compute_scores(void)
{
    int16_t players = num_players;
    for (int16_t player = 1; player <= players; player++) {
        int16_t *row = score_rows[player];
        row[SCORE_PLAYER_WORD] = player;
        int16_t units = score_count_units(player);
        row[SCORE_UNITS_WORD] = (int16_t)(player_units_aboard[player] + units);
        int16_t ore = score_count_ore(player);
        row[SCORE_ORE_WORD] = (int16_t)(player_ore_aboard[player] + ore);
        row[SCORE_TIE_WORD] = player_astronefs_owned[player];
    }
    sort_scores(score_rows[0]);
}

/* $25C04: the score screen on a copy of the front: compute_scores' rows, best first, SCORE_ROW_STEP apart and centred
 * on SCORES_MIDDLE_Y, then the screens swapped */
void draw_scores(void)
{
    compute_scores();
    int16_t first_y = (int16_t)(SCORES_MIDDLE_Y - (int16_t)((num_players - 2) * SCORE_ROW_STEP));
    copy_32000_bytes(screen_front, screen_back);
    for (int16_t rank = 1; rank <= num_players; rank++) {
        const int16_t *row = score_rows[rank];
        draw_score_row(LEGACY_IMAGE, row[SCORE_PLAYER_WORD], (int16_t)(first_y + (rank - 1) * SCORE_ROW_STEP),
                       row[SCORE_UNITS_WORD], row[SCORE_ORE_WORD]);
    }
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
static int press_waited(uint32_t button_pc, uint32_t key_pc)
{
    uint16_t buttons, key;
    while (sched_poll16(LOW_MEMORY, LEGACY_ADDRESS(&mouse_buttons), button_pc, &buttons)) {
        if (buttons >> 8)
            return 1;
        if (!sched_poll16(LOW_MEMORY, LEGACY_ADDRESS(&last_key), key_pc, &key))
            return 0;
        if (key >> 8)
            return 1;
    }
    return 0;
}

/* $25F9E: "RESET YOUR COMPUTER" (the original's at $25FCA) over the saved picture, then the original hangs for good
 * (`bra.s *` at HALT_PC). On target the C hangs too (after ringing HALT_PC, sched_target.c); on the host it returns
 * there, where the harness stops the original (catalog `stop`), and every caller returns at once after it -- the
 * original never comes back. */
#ifndef FMP_TARGET
int g_game_halted;
#endif

void halt_reset_computer(void)
{
    copy_32000_bytes(pak_screen_buffer, screen_back);
    show_message(LEGACY_IMAGE, LEGACY_ADDRESS("RESET YOUR COMPUTER"));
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
void end_of_game(void)
{
    prompt_game_disk(LEGACY_IMAGE);
    compute_scores();
    sfx_13();
    draw_terrain(LEGACY_IMAGE, LEGACY_ADDRESS(map_current), view_col, view_row, 1);
    load_file("astrofin.spr", pak_screen_buffer);
    draw_sprite(0, END_PICTURE_X, 0, screen_back, pak_screen_buffer);
    copy_32000_bytes(screen_back, pak_screen_buffer);
    char winner_text[WINNER_TEXT_BYTES];
    int16_t winner = score_rows[1][SCORE_PLAYER_WORD];
    crt_strcpy(winner_text, player_names[winner]);
    crt_strcat(winner_text, " WINS !");
    show_message_at(LEGACY_IMAGE, LEGACY_ADDRESS(winner_text), WINNER_TEXT_Y);
    swap_screens();
    uint16_t playing;
    do
        if (!sched_poll16(LOW_MEMORY, LEGACY_ADDRESS(&sample_playing), END_FANFARE_WAIT_PC, &playing))
            return;
    while (playing);
    sfx_13();
    if (!input_released_polled() || !press_waited(END_PRESS_BUTTON_PC, END_PRESS_KEY_PC))
        return;
    copy_32000_bytes(pak_screen_buffer, screen_back);
    swap_screens();
    draw_scores();
    if (!input_released_polled() || !press_waited(END_SCORES_BUTTON_PC, END_SCORES_KEY_PC))
        return;
    halt_reset_computer();
}
