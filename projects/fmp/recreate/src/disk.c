/* disk module helpers, verified against the original by test/test_catalog.py (gen_misc.py). */
#include "machine.h"
#include "hw.h"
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

/* $1D7F8: a loaded .PAK container starts with a long offset per entry, from the container's start */
uint32_t pak_entry(uint8_t *image, uint32_t container, int16_t index)
{
    return container + be32(image + (container + (uint32_t)((int32_t)index * 4)));
}

/* $1D644: walk_game_state's saving callback -- the variable's bytes to the cursor (the library memmove, a
 * word count), and the cursor past them */
uint32_t pack_bytes(uint8_t *image, uint32_t var, uint32_t cursor, int16_t size)
{
    crt_memmove(image, var, cursor, (uint16_t)size);
    return cursor + (uint32_t)(int32_t)size;
}

/* $1D66C: ...and the loading one */
uint32_t unpack_bytes(uint8_t *image, uint32_t var, uint32_t cursor, int16_t size)
{
    crt_memmove(image, cursor, var, (uint16_t)size);
    return cursor + (uint32_t)(int32_t)size;
}

/* walk_game_state's mover: the original calls it through the pointer its caller passed, which is always
 * one of these two entries */
static uint32_t move_state(uint8_t *image, uint32_t mover, uint32_t var, uint32_t cursor, uint16_t size)
{
    if (mover == PACK_BYTES_ENTRY)
        return pack_bytes(image, var, cursor, (int16_t)size);
    return unpack_bytes(image, var, cursor, (int16_t)size);
}

/* $1D6BC: every saved variable through `mover`, from `cursor` on -- the variables themselves, or the bytes
 * the board maps, the unit table and each player's hold list and command list point at -- and the cursor
 * past the last */
uint32_t walk_game_state(uint8_t *image, uint32_t cursor, uint32_t mover)
{
    cursor = move_state(image, mover, PLAYER_ACTIVE, cursor, PLAYER_WORDS_BYTES);
    cursor = move_state(image, mover, PLAYER_VIEW_STATE, cursor, (MAX_PLAYERS + 1) * PLAYER_VIEW_RECORD);
    cursor = move_state(image, mover, be32(image + UNIT_MAP_PTR), cursor, BOARD_HEXES);
    cursor = move_state(image, mover, be32(image + PONTOON_MAP_PTR), cursor, BOARD_HEXES);
    cursor = move_state(image, mover, be32(image + UNIT_TABLE_PTR), cursor, UNIT_TABLE_SAVE_BYTES);
    cursor = move_state(image, mover, ORE_ABOARD, cursor, PLAYER_WORDS_BYTES);
    cursor = move_state(image, mover, ASTRONEFS_OWNED, cursor, PLAYER_WORDS_BYTES);
    cursor = move_state(image, mover, OWNED_ASTRONEF_SLOTS, cursor, OWNED_ASTRONEF_SLOTS_BYTES);
    cursor = move_state(image, mover, SAVED_ACTION_POINTS, cursor, PLAYER_WORDS_BYTES);
    for (uint32_t player = 1; player <= MAX_PLAYERS; player++)
        cursor = move_state(image, mover, be32(image + PLAYER_UNIT_LISTS + 4 * player), cursor, UNIT_LIST_LEN);
    cursor = move_state(image, mover, PLAYER_ORE_ABOARD, cursor, PLAYER_WORDS_BYTES);
    cursor = move_state(image, mover, PLAYER_UNITS_ABOARD, cursor, PLAYER_WORDS_BYTES);
    cursor = move_state(image, mover, ALLIANCE_MATRIX, cursor, ALLIANCE_MATRIX_BYTES);
    for (uint32_t player = 1; player <= MAX_PLAYERS; player++)
        cursor = move_state(image, mover, be32(image + AI_COMMANDS + 4 * player), cursor, AI_COMMANDS_BYTES);
    return cursor;
}

/* $1D694: the whole state into SAVE_BUFFER */
uint32_t pack_game_state(uint8_t *image)
{
    return walk_game_state(image, be32(image + SAVE_BUFFER), PACK_BYTES_ENTRY);
}

/* $1D6A8: ...and back out of it */
uint32_t unpack_game_state(uint8_t *image)
{
    return walk_game_state(image, be32(image + SAVE_BUFFER), UNPACK_BYTES_ENTRY);
}

/* transfer_game_file's two function pointers, which its callers only ever set to these bindings */
static int16_t open_game_file(uint8_t *image, uint32_t open_fn, uint32_t name)
{
    return (int16_t)(open_fn == GEMDOS_FCREATE_ENTRY ? gemdos_fcreate(image, name, 0) : gemdos_fopen(image, name, 0));
}

static int32_t move_game_bytes(uint8_t *image, uint32_t io_fn, int16_t handle, uint32_t buffer, uint32_t count)
{
    return io_fn == GEMDOS_FWRITE_ENTRY ? gemdos_fwrite(image, handle, buffer, count) : gemdos_fread(image, handle, buffer, count);
}

/* $1D510: one routine for saving and loading: the file opened by `open_fn`, then each part of the game moved
 * by `io_fn` -- the settings, the tide schedule, the astronefs and turrets, the players' names and kinds, the
 * emblem bank and the packed state. -1 when the open or a transfer fails (the file then left open), else 0. */
int32_t transfer_game_file(uint8_t *image, uint32_t name, uint32_t open_fn, uint32_t io_fn)
{
    int16_t handle = open_game_file(image, open_fn, name);
    if (handle < 0)
        return -1;
    /* the emblem bank's and the packed state's pointers are read here, before any transfer, where the
     * original reads each just before its own: the same unless a transfer overwrote one of them */
    const struct { uint32_t address, bytes; } parts[] = {
        {NUM_PLAYERS, 2}, {TURN_NUMBER, 2}, {TIDE_SCHEDULE, TIDE_SCHEDULE_TURNS}, {PLAYER_ASTRONEF, PLAYER_WORDS_BYTES},
        {PLAYER_TURRETS, (MAX_PLAYERS + 1) * PLAYER_TURRET_STRIDE}, {PLAYER_NAMES + PLAYER_NAME_BYTES, MAX_PLAYERS * PLAYER_NAME_BYTES},
        {TIME_LIMIT, 2}, {PLAYER_KIND, PLAYER_WORDS_BYTES}, {be32(image + EMBLEM_SPRITES), EMBLEM_BANK_BYTES},
        {be32(image + SAVE_BUFFER), SAVE_BUFFER_BYTES},
    };
    for (uint32_t i = 0; i < sizeof parts / sizeof parts[0]; i++)
        if (move_game_bytes(image, io_fn, handle, parts[i].address, parts[i].bytes) < 0)
            return -1;
    gemdos_fclose(image, handle);
    return 0;
}


/* ---- save_or_load_dialog ($1D39A) ---- */
#define SAVE_DIALOG_COL8    5                    /* file_selector's window: cell column, row */
#define SAVE_DIALOG_Y       0x18
#define SAVE_EXTENSION      FMP_ADDR(0x1d498u)   /* "FUL" */
#define SAVE_PATTERN        FMP_ADDR(0x1d49cu)   /* "*.FUL" */
#define WRITE_ERROR_TEXT    FMP_ADDR(0x1d4a2u)   /* "WRITE ERROR" */
#define READ_ERROR_TEXT     FMP_ADDR(0x1d4aeu)   /* "READ ERROR" */
#define DIALOG_FAILED       (-1)

/* the screen as it was before a dialog, back from the back screen (pointer hidden over the copy) */
static void restore_dialog_screen(uint8_t *image)
{
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    xbios_vsync(image);
    copy_32000_bytes(image, be32(image + SCREEN_BACK_PTR), be32(image + SCREEN_FRONT_PTR));
    set_mouse_hidden(image, 0);
    xbios_vsync(image);
}

/* $1D39A: the file selector over *.FUL (in save mode when `saving`), the front screen kept on the back one; the chosen
 * file saved (save_game_file) or loaded (load_game_file), WRITE ERROR / READ ERROR shown on a failure. 0, or -1 when
 * cancelled or failed. The names' block is Malloc'd for the selector and freed. */
int16_t save_or_load_dialog(uint8_t *image, int16_t saving)
{
    uint32_t names = begin_file_dialog(image);
    uint32_t chosen = file_selector(image, SAVE_DIALOG_COL8, SAVE_DIALOG_Y, names, saving, SAVE_EXTENSION, 0, 0,
                                    SAVE_PATTERN);
    int16_t result = 0;
    if (!chosen) {
        result = DIALOG_FAILED;
    } else if (saving) {
        if (save_game_file(image, chosen) < 0) {
            show_message_wait(image, WRITE_ERROR_TEXT);
            result = DIALOG_FAILED;
        }
    } else if (load_game_file(image, chosen) < 0) {
        show_message_wait(image, READ_ERROR_TEXT);
        result = DIALOG_FAILED;
    }
    gemdos_mfree(image, names);
    restore_dialog_screen(image);
    return result;
}

/* ---- save_game_dialog ($1D328) ---- */
#define SAVE_DIALOG_CURSOR_SHAPE 1               /* CURSOR_SHAPES' first, as the overview's */

/* $1D328: the mid-game save. The turn timer stopped, the cursor hidden over a VBL while the player swaps to the save disk,
 * then the dialog in save mode under shape 1's cursor; the cursor's shape put back, the board redrawn, the timer running
 * again. The save buffer already holds the turn's state (pack_game_state at the turn's start). */
void save_game_dialog(uint8_t *image)
{
    wr16(image + TIMER_RUNNING, 0);
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    prompt_save_disk(image);
    uint32_t cursor = set_mouse_cursor_shape(image, CURSOR_SHAPE_KEEP, 0);
    set_mouse_cursor_shape(image, SAVE_DIALOG_CURSOR_SHAPE, 0);
    set_mouse_hidden(image, 0);
    save_or_load_dialog(image, 1);
    set_mouse_cursor_shape(image, CURSOR_SHAPE_CUSTOM, cursor);
    redraw_board(image);
    wr16(image + TIMER_RUNNING, 1);
}

/* $1D4BA: the game file written (the state packed beforehand by the caller) */
int16_t save_game_file(uint8_t *image, uint32_t name)
{
    return (int16_t)transfer_game_file(image, name, GEMDOS_FCREATE_ENTRY, GEMDOS_FWRITE_ENTRY);
}

/* $1D4E0: the game file read, then the state unpacked -- whether the read worked or not */
int16_t load_game_file(uint8_t *image, uint32_t name)
{
    int16_t result = (int16_t)transfer_game_file(image, name, GEMDOS_FOPEN_ENTRY, GEMDOS_FREAD_ENTRY);
    unpack_game_state(image);
    return result;
}

/* $26482 (glue; d7 out): the FDC's settling delay -- a dbf loop from FDC_DELAY_COUNT down past 0, d7's low word
 * left at -1 (the counter's word, the high word cleared by its moveq) */
void fdc_delay(uint8_t *image, uint32_t *out)
{
    (void)image;
    volatile int16_t count = FDC_DELAY_COUNT;
    while (count-- != 0)
        ;
    out[0] = (uint16_t)count;
}

/* $26466 (glue; d7 out, fdc_delay's): the settling delay, then until the FDC's interrupt line (GPIP bit 5) is low --
 * the command done. Seven nops per poll in the original, which no case can see */
void fdc_wait_done(uint8_t *image, uint32_t *out)
{
    fdc_delay(image, out);
    while (hw_read8(MFP_GPIP) & GPIP_FDC_IRQ)
        ;
}


/* ---- the protection's FDC glue (a0 = FDC_DATA) ---- */
#define DMA_SECTOR_COUNT    1
#define FDC_READ_SECTOR     0x80                 /* type II command: read one sector, no flags */

/* the mode word set to `mode`, then the settling delay (its d7 dropped: each caller's own last delay sets d7) */
void dma_select(uint8_t *image, uint32_t fdc, uint16_t mode)
{
    uint32_t delay;
    hw_write16(fdc + DMA_MODE_OFFSET, mode);
    fdc_delay(image, &delay);
}

/* $263F4 (glue; a0 = FDC_DATA, a2 = the buffer, d2 = the sector; d1, d4 and d7 out): one sector read by DMA into a2
 * -- the counter set to a2 (low, mid, high), the FDC's sector register to d2, the DMA's count to 1 (the direction
 * toggled to reset it), the read command, the wait; d4 = the counter read back (high, mid, low): where the transfer
 * stopped. d1 is what the address split left: a2's low word byte-swapped (ror.w #8) in the high word after the
 * swap, a2's high word low */
void fdc_read_sector_ids(uint8_t *image, uint32_t fdc, uint32_t buffer, uint16_t sector, uint32_t *out)
{
    hw_write8(DMA_ADDR_LOW, buffer);
    hw_write8(DMA_ADDR_MID, buffer >> 8);
    hw_write8(DMA_ADDR_HIGH, buffer >> 16);
    uint16_t swapped = (uint16_t)((buffer & 0xff) << 8 | (buffer & 0xffff) >> 8);
    out[0] = (uint32_t)swapped << 16 | buffer >> 16;
    dma_select(image, fdc, DMA_SELECT_FDC_SECTOR);
    hw_write16(fdc, sector);
    uint32_t delay;
    fdc_delay(image, &delay);
    hw_write16(fdc + DMA_MODE_OFFSET, DMA_SELECT_COUNT);
    hw_write16(fdc + DMA_MODE_OFFSET, DMA_SELECT_COUNT | DMA_WRITE_DIRECTION);
    dma_select(image, fdc, DMA_SELECT_COUNT);
    hw_write16(fdc, DMA_SECTOR_COUNT);
    fdc_delay(image, &delay);
    dma_select(image, fdc, DMA_SELECT_FDC_COMMAND);
    hw_write16(fdc, FDC_READ_SECTOR);
    fdc_wait_done(image, &out[2]);
    uint32_t high = hw_read8(DMA_ADDR_HIGH), mid = hw_read8(DMA_ADDR_MID);
    out[1] = high << 16 | mid << 8 | hw_read8(DMA_ADDR_LOW);
}

/* $2645A (glue; a0 = FDC_DATA, d1 in; d1 and d7 out): the FDC's status into d1's low word (its high word kept), the
 * command register selected first. Named for what reading the status does: it ends a type I command's busy state */
void fdc_force_interrupt(uint8_t *image, uint32_t fdc, uint32_t d1, uint32_t *out)
{
    dma_select(image, fdc, DMA_SELECT_FDC_COMMAND);
    out[0] = (d1 & 0xffff0000u) | hw_read16(fdc);
    fdc_delay(image, &out[1]);
}
