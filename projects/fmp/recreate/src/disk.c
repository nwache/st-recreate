/* disk module: the saved game -- its state packed and unpacked, the file written and read, the dialogs -- verified
 * against the original on the target (make test; gen_misc.py and the save batches). Native (batch 143): the state it
 * walks is world_state.c's and the other modules' pinned data. */
#include "machine.h"
#include "misc.h"
#include "crt0.h"
#include "players.h"
#include "scores.h"
#include "ai_script.h"
#include "tos.h"
#include "gfx.h"
#include "text.h"
#include "cursor.h"
#include "panels.h"
#include "screen.h"
#include "sound.h"
#include "fmp_at.h"

/* the save files' extension and search pattern, pinned in TEXT where the original keeps them: the kit's Fsfirst model,
 * like TOS's own, records the pattern's address in the DTA, so the address is part of what the selector leaves */
FMP_AT(0x1d498) const char save_extension[] = "FUL";
FMP_AT(0x1d49c) const char save_pattern[] = "*.FUL";

/* $1D7F8: a loaded .PAK container starts with a long offset per entry, from the container's start (the index a signed
 * word, as `ext.l; lsl.l #2`) */
uint8_t *pak_entry(uint8_t *container, int16_t index)
{
    return container + be32(container + (int32_t)index * 4);
}

/* $1D644: walk_game_state's saving callback -- the variable's bytes to the cursor (the library memmove, a word count),
 * and the cursor past them */
uint8_t *pack_bytes(const uint8_t *var, uint8_t *cursor, int16_t size)
{
    crt_memmove(var, cursor, (uint16_t)size);
    return cursor + size;
}

/* $1D66C: ...and the loading one */
uint8_t *unpack_bytes(uint8_t *var, uint8_t *cursor, int16_t size)
{
    crt_memmove(cursor, var, (uint16_t)size);
    return cursor + size;
}

/* walk_game_state's mover: the original calls it through the pointer its caller passed, which is always one of these
 * two entries */
static uint8_t *move_state(uint32_t mover, void *var, uint8_t *cursor, uint16_t size)
{
    if (mover == PACK_BYTES_ENTRY)
        return pack_bytes(var, cursor, (int16_t)size);
    return unpack_bytes(var, cursor, (int16_t)size);
}

/* $1D6BC: every saved variable through `mover`, from `cursor` on -- the variables themselves, or the bytes the board
 * maps, the unit table and each player's hold list and command list point at -- and the cursor past the last */
uint8_t *walk_game_state(uint8_t *cursor, uint32_t mover)
{
    cursor = move_state(mover, player_active, cursor, sizeof player_active);
    cursor = move_state(mover, player_view_state, cursor, sizeof player_view_state);
    cursor = move_state(mover, unit_map, cursor, BOARD_HEXES);
    cursor = move_state(mover, pontoon_map, cursor, BOARD_HEXES);
    cursor = move_state(mover, unit_table, cursor, UNIT_TABLE_SAVE_BYTES);
    cursor = move_state(mover, ore_aboard, cursor, sizeof ore_aboard);
    cursor = move_state(mover, player_astronefs_owned, cursor, sizeof player_astronefs_owned);
    cursor = move_state(mover, owned_astronef_slots, cursor, sizeof owned_astronef_slots);
    cursor = move_state(mover, saved_action_points, cursor, sizeof saved_action_points);
    for (int player = 1; player <= MAX_PLAYERS; player++)
        cursor = move_state(mover, player_unit_lists[player], cursor, UNIT_LIST_LEN);
    cursor = move_state(mover, player_ore_aboard, cursor, sizeof player_ore_aboard);
    cursor = move_state(mover, player_units_aboard, cursor, sizeof player_units_aboard);
    cursor = move_state(mover, alliance_matrix, cursor, sizeof alliance_matrix);
    for (int player = 1; player <= MAX_PLAYERS; player++)
        cursor = move_state(mover, ai_commands[player], cursor, AI_COMMANDS_BYTES);
    return cursor;
}

/* $1D694: the whole state into save_buffer */
uint8_t *pack_game_state(void)
{
    return walk_game_state(save_buffer, PACK_BYTES_ENTRY);
}

/* $1D6A8: ...and back out of it */
uint8_t *unpack_game_state(void)
{
    return walk_game_state(save_buffer, UNPACK_BYTES_ENTRY);
}

/* transfer_game_file's two function pointers, which its callers only ever set to these bindings */
static int16_t open_game_file(uint32_t open_fn, const char *name)
{
    return (int16_t)(open_fn == GEMDOS_FCREATE_ENTRY ? gemdos_fcreate(name, 0) : gemdos_fopen(name, 0));
}

static int32_t move_game_bytes(uint32_t io_fn, int16_t handle, void *buffer, uint32_t count)
{
    return io_fn == GEMDOS_FWRITE_ENTRY ? gemdos_fwrite(handle, buffer, count) : gemdos_fread(handle, buffer, count);
}

/* the game file's parts, in its order. The emblem bank's and the packed state's pointers are read here, before any
 * transfer, where the original reads each just before its own: the same unless a transfer overwrote one of them */
struct file_part { void *at; uint32_t bytes; };
#define GAME_FILE_PARTS { \
        {&num_players, sizeof num_players}, {&turn_number, sizeof turn_number}, {tide_schedule, sizeof tide_schedule}, \
        {player_astronef, sizeof player_astronef}, {player_turrets, sizeof player_turrets}, \
        {player_names[1], MAX_PLAYERS * PLAYER_NAME_BYTES}, {&time_limit, sizeof time_limit}, \
        {player_is_computer, sizeof player_is_computer}, {emblem_sprites, EMBLEM_BANK_BYTES}, {save_buffer, SAVE_BUFFER_BYTES}, \
    }

/* $1D510: one routine for saving and loading: the file opened by `open_fn`, then each part of the game moved by
 * `io_fn` -- the settings, the tide schedule, the astronefs and turrets, the players' names and kinds, the emblem bank
 * and the packed state. -1 when the open or a transfer fails (the file then left open), else 0. The original takes a
 * short transfer -- a full disk's, a truncated file's -- for a success; the release wants every byte moved, always
 * closes the file, and deletes what a failed save left of it. */
int32_t transfer_game_file(const char *name, uint32_t open_fn, uint32_t io_fn)
{
    int16_t handle = open_game_file(open_fn, name);
    if (handle < 0)
        return -1;
    const struct file_part parts[] = GAME_FILE_PARTS;
#ifdef FMP_PINNED
    for (uint32_t i = 0; i < sizeof parts / sizeof parts[0]; i++)
        if (move_game_bytes(io_fn, handle, parts[i].at, parts[i].bytes) < 0)
            return -1;
    gemdos_fclose(handle);
    return 0;
#else
    int whole = 1;
    for (uint32_t i = 0; whole && i < sizeof parts / sizeof parts[0]; i++)
        whole = move_game_bytes(io_fn, handle, parts[i].at, parts[i].bytes) == (int32_t)parts[i].bytes;
    if (gemdos_fclose(handle) >= 0 && whole)
        return 0;
    if (open_fn == GEMDOS_FCREATE_ENTRY)
        gemdos_fdelete(name);
    return -1;
#endif
}


/* ---- save_or_load_dialog ($1D39A) ---- */
#define SAVE_DIALOG_COL8    5                    /* file_selector's window: cell column, row */
#define SAVE_DIALOG_Y       0x18
#define DIALOG_FAILED       (-1)

/* the screen as it was before a dialog, back from the back screen (pointer hidden over the copy) */
static void restore_dialog_screen(void)
{
    set_mouse_hidden(1);
    xbios_vsync();
    xbios_vsync();
    copy_32000_bytes(screen_back, screen_front);
    set_mouse_hidden(0);
    xbios_vsync();
}

/* $1D39A: the file selector over *.FUL (in save mode when `saving`), the front screen kept on the back one; the chosen
 * file saved (save_game_file) or loaded (load_game_file), WRITE ERROR / READ ERROR shown on a failure. 0, or -1 when
 * cancelled or failed. The names' block is Malloc'd for the selector and freed. */
int16_t save_or_load_dialog(int16_t saving)
{
    char *names = begin_file_dialog();
    const char *chosen = file_selector(SAVE_DIALOG_COL8, SAVE_DIALOG_Y, names, saving, save_extension, 0, 0, save_pattern);
    int16_t result = 0;
    if (!chosen) {
        result = DIALOG_FAILED;
    } else if (saving) {
        if (save_game_file(chosen) < 0) {
            show_message_wait("WRITE ERROR");
            result = DIALOG_FAILED;
        }
    } else if (load_game_file(chosen) < 0) {
        show_message_wait("READ ERROR");
        result = DIALOG_FAILED;
    }
    gemdos_mfree(names);
    restore_dialog_screen();
    return result;
}

#ifndef FMP_PINNED
/* ---- the release's load dialog ---- */
/* THE FIX. The original starts the game first and then asks for a saved one until it gets one: no way back from a
 * cancel. The release asks from the main menu, before the game takes its memory: the chosen file is read whole into a
 * block (choose_saved_game), which game_main moves into place once its buffers exist (restore_saved_game). On
 * floppies the save disk goes in here, and game_main's own prompt_game_disk asks for the game's back. */
static uint8_t *chosen_game;                     /* the chosen file, Malloc'd; 0 none */

static uint32_t game_file_bytes(void)
{
    const struct file_part parts[] = GAME_FILE_PARTS;
    uint32_t bytes = 0;
    for (uint32_t i = 0; i < sizeof parts / sizeof parts[0]; i++)
        bytes += parts[i].bytes;
    return bytes;
}

/* a file as the game saves them: its first words, the players and the turn, in range */
static int game_file_valid(const uint8_t *file)
{
    int16_t players = (int16_t)be16(file), turn = (int16_t)be16(file + sizeof num_players);
    return players >= 1 && players <= MAX_PLAYERS && turn >= 1 && turn <= LAST_TURN;
}

/* the file whole in a block, or 0: it does not open, is short, or is no saved game */
static uint8_t *read_game_file(const char *name)
{
    uint32_t bytes = game_file_bytes();
    int16_t handle = (int16_t)gemdos_fopen(name, 0);
    if (handle < 0)
        return 0;
    uint8_t *block = (uint8_t *)(uintptr_t)gemdos_malloc(bytes);
    int whole = block && gemdos_fread(handle, block, bytes) == (int32_t)bytes;
    gemdos_fclose(handle);
    if (whole && game_file_valid(block))
        return block;
    if (block)
        gemdos_mfree(block);
    return 0;
}

/* the main menu's "load a game": on floppies the save disk asked for, then the selector over *.FUL in the game's
 * palette, again after a READ ERROR. 1 when a game was read, 0 when cancelled (the menu then redraws itself). The input
 * that opened it is let go first and the one that closed it last: the menu would take a held click for a choice */
int choose_saved_game(void)
{
    uint8_t *game_dir_sprites = dir_sprites;
    uint8_t *selector_sprites = load_file("dir.spr", 0);
    if (!selector_sprites)
        return 0;
    dir_sprites = selector_sprites;
    wait_input_released();
    set_mouse_hidden(1);
    xbios_setpalette(game_palette);
    xbios_vsync();
    if (!on_hard_disk()) {
        copy_32000_bytes(screen_front, screen_back);
        show_message(SAVE_DISK_PROMPT);
        swap_screens();
        wait_for_press();
        wait_input_released();
    }
    const char *chosen;
    do {
        char *names = begin_file_dialog();
        chosen = file_selector(SAVE_DIALOG_COL8, SAVE_DIALOG_Y, names, 0, save_extension, 0, 0, save_pattern);
        chosen_game = chosen ? read_game_file(chosen) : 0;
        if (chosen && !chosen_game)
            show_message_wait("READ ERROR");
        gemdos_mfree(names);
        restore_dialog_screen();
        wait_input_released();
    } while (chosen && !chosen_game);
    gemdos_mfree(selector_sprites);
    dir_sprites = game_dir_sprites;
    return chosen_game != 0;
}

/* the chosen game's parts to their places and its state unpacked; its block freed */
void restore_saved_game(void)
{
    const struct file_part parts[] = GAME_FILE_PARTS;
    uint8_t *from = chosen_game;
    for (uint32_t i = 0; i < sizeof parts / sizeof parts[0]; from += parts[i].bytes, i++)
        crt_memmove(from, parts[i].at, (uint16_t)parts[i].bytes);
    unpack_game_state();
    gemdos_mfree(chosen_game);
    chosen_game = 0;
}
#endif

/* ---- save_game_dialog ($1D328) ---- */
#define SAVE_DIALOG_CURSOR_SHAPE 1               /* CURSOR_SHAPES' first, as the overview's */

/* $1D328: the mid-game save. The turn timer stopped, the cursor hidden over a VBL while the player swaps to the save disk,
 * then the dialog in save mode under shape 1's cursor; the cursor's shape put back, the board redrawn, the timer running
 * again. The save buffer already holds the turn's state (pack_game_state at the turn's start). */
void save_game_dialog(void)
{
    timer_running = 0;
    set_mouse_hidden(1);
    xbios_vsync();
    prompt_save_disk();
    const uint16_t *cursor = set_mouse_cursor_shape(CURSOR_SHAPE_KEEP, 0);
    set_mouse_cursor_shape(SAVE_DIALOG_CURSOR_SHAPE, 0);
    set_mouse_hidden(0);
    save_or_load_dialog(1);
    set_mouse_cursor_shape(CURSOR_SHAPE_CUSTOM, cursor);
    redraw_board();
    timer_running = 1;
}

/* $1D4BA: the game file written (the state packed beforehand by the caller) */
int16_t save_game_file(const char *name)
{
    return (int16_t)transfer_game_file(name, GEMDOS_FCREATE_ENTRY, GEMDOS_FWRITE_ENTRY);
}

/* $1D4E0: the game file read, then the state unpacked -- whether the read worked or not */
int16_t load_game_file(const char *name)
{
    int16_t result = (int16_t)transfer_game_file(name, GEMDOS_FOPEN_ENTRY, GEMDOS_FREAD_ENTRY);
    unpack_game_state();
    return result;
}
