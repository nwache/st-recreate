/* The emblem editor (EMBLEMES.TOS): its own routines, verified spliced into EMBLEMES.TOS (make test; emblemes/test/
 * gen_emblem1.py). The library it calls is the game's C (crt_memmove, ...), which the editor shares routine for
 * routine (tools/compare_routines.py). */
#include <stdint.h>
#include "machine.h"
#include "fmp_at.h"
#include "emblem.h"
#include "crt0.h"
#include "gfx.h"
#include "misc.h"
#include "cursor.h"
#include "text.h"
#include "tos.h"
#include "ikbd.h"
#include "sched.h"
#include "screen.h"
#include "menu.h"
#include "turn.h"

_Static_assert(EDITOR_BANK_BYTES <= EMBLEM_BLOCK_MAX, "load_emblem_bank's scratch block must hold the editor's bank");
_Static_assert(FILL_FRAME_WORDS * 2 <= SCREEN_ROW_BYTES * SCREEN_ROWS, "flood_fill's seed list must fit spare_screen");
EMB_AT(0x15716) uint8_t *editor_screen;
EMB_AT(0x1571a) uint8_t *spare_screen;
EMB_AT(0x1571e) uint8_t *emblem_bank;
EMB_AT(0x15722) uint8_t *undo_bank;
EMB_AT(0x14d30) const uint16_t pixel_bit_masks[PIXEL_MASKS] = {
    0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100,
    0x0080, 0x0040, 0x0020, 0x0010, 0x0008, 0x0004, 0x0002, 0x0001};

/* $10906: the emblem's first EMBLEM_UNDO_BYTES copied into undo_bank (crt_memmove: source first) */
void save_undo(void)
{
    crt_memmove(emblem_bank, undo_bank, EMBLEM_UNDO_BYTES);
}

/* $10924: undo_bank's copy put back over the emblem */
void restore_undo(void)
{
    crt_memmove(undo_bank, emblem_bank, EMBLEM_UNDO_BYTES);
}

/* $10942: one cell of the zoomed grid at (x, y), GRID_CELL_SPAN pixels across and down, in colour (fill_rect) */
void draw_grid_cell(int16_t x, int16_t y, int16_t colour)
{
    fill_rect(x, y, (int16_t)(x + GRID_CELL_SPAN), (int16_t)(y + GRID_CELL_SPAN), colour);
}

/* the first plane word of pixel (x, y)'s group: the row at width * y groups -- the original's word arithmetic (muls,
 * then asl.w and addq.w on the low word, ext.l), so a row past 4 KB wraps as its does -- then the group (x >> 4,
 * arithmetic) */
static uint16_t *pixel_group(const uint8_t *sprite, int16_t x, int16_t y)
{
    int16_t row = (int16_t)(uint16_t)(((uint32_t)(sprite[0] * y) << GROUP_BYTES_SHIFT) + SPRITE_PIXELS);
    int16_t group = (int16_t)(uint16_t)((uint32_t)(x >> GROUP_SHIFT) << GROUP_BYTES_SHIFT);
    return (uint16_t *)(uintptr_t)(sprite + row + group);
}

/* $109D2: pixel (x, y) of the sprite set to colour: its bit set in each plane whose bit colour has, cleared in
 * the others */
void set_emblem_pixel(uint8_t *sprite, int16_t x, int16_t y, int16_t colour)
{
    uint16_t *plane = pixel_group(sprite, x, y);
    uint16_t bit = pixel_bit_masks[x & PIXEL_IN_GROUP];
    for (int16_t n = 0; n < SPRITE_PLANES; n++, plane++) {
        if (colour & (1 << n))
            *plane |= bit;
        else
            *plane &= (uint16_t)~bit;
    }
}

/* $10A6C: pixel (x, y)'s colour 0-15, a bit from each plane */
uint16_t get_emblem_pixel(const uint8_t *sprite, int16_t x, int16_t y)
{
    const uint16_t *plane = pixel_group(sprite, x, y);
    uint16_t bit = pixel_bit_masks[x & PIXEL_IN_GROUP];
    uint16_t colour = 0;
    for (int16_t n = 0; n < SPRITE_PLANES; n++, plane++)
        if (*plane & bit)
            colour = (uint16_t)(colour + (1 << n));
    return colour;
}

/* $10970: set_emblem_pixel on the emblem (emblem_bank's sprite) */
void plot_emblem_pixel(int16_t x, int16_t y, int16_t colour)
{
    set_emblem_pixel(pak_entry(emblem_bank, 0), x, y, colour);
}

/* $10CDC: row y set to colour from the smaller x to the larger, both included */
void fill_emblem_span(uint8_t *sprite, int16_t x0, int16_t x1, int16_t y, int16_t colour)
{
    if (x1 < x0) {
        int16_t swap = x0;
        x0 = x1;
        x1 = swap;
    }
    for (int16_t x = x0; x <= x1; x = (int16_t)(x + 1))
        set_emblem_pixel(sprite, x, y, colour);
}

/* $10858: the emblem's whole area (GRID_COLUMNS x GRID_ROWS from EMBLEM_LEFT, EMBLEM_TOP) set to colour; nothing drawn */
void fill_emblem(int16_t colour)
{
    uint8_t *sprite = pak_entry(emblem_bank, 0);
    for (int16_t y = EMBLEM_TOP; y < EMBLEM_TOP + GRID_ROWS; y++)
        for (int16_t x = EMBLEM_LEFT; x < EMBLEM_LEFT + GRID_COLUMNS; x++)
            set_emblem_pixel(sprite, x, y, colour);
}

/* $1089C: the zoomed grid from (x, y): each of the emblem's pixels a cell, GRID_CELL_PITCH pixels apart */
void draw_zoom_grid(int16_t x, int16_t y)
{
    const uint8_t *sprite = pak_entry(emblem_bank, 0);
    int16_t cell_y = y;
    for (int16_t row = 0; row < GRID_ROWS; row++, cell_y = (int16_t)(cell_y + GRID_CELL_PITCH)) {
        int16_t cell_x = x;
        for (int16_t column = 0; column < GRID_COLUMNS; column++, cell_x = (int16_t)(cell_x + GRID_CELL_PITCH))
            draw_grid_cell(cell_x, cell_y, (int16_t)get_emblem_pixel(sprite, (int16_t)(column + EMBLEM_LEFT),
                                                                     (int16_t)(row + EMBLEM_TOP)));
    }
}

/* a seed pushed: the count raised, the column stored at it, then the row at the count read again (as the original
 * does: in the pinned builds' frame seed 50's column has just overwritten the count; the release's never overlaps);
 * 0 when a store would reach past the frame */
static int push_seed(int16_t *frame, int16_t x, int16_t y)
{
    int16_t n = (int16_t)(frame[FILL_SEED_COUNT] + 1);
    frame[FILL_SEED_COUNT] = n;
    if (n < 0 || n > FILL_SEEDS_IN_FRAME)
        return 0;
    frame[FILL_SEED_COLUMNS + n] = x;
    n = frame[FILL_SEED_COUNT];
    if (n < 0 || FILL_SEED_ROWS + n >= FILL_FRAME_WORDS)
        return 0;
    frame[FILL_SEED_ROWS + n] = y;
    return 1;
}

/* the runs of `target` along row y from the span's left end to its right (read each time: a push may land on it),
 * one seed each; 0 when a push would reach past the frame */
static int seed_row(int16_t *frame, const uint8_t *sprite, int16_t y, uint16_t target)
{
    int16_t x = frame[FILL_SPAN_LEFT];
    while (x <= frame[FILL_SPAN_RIGHT]) {
        while (get_emblem_pixel(sprite, x, y) != target && x <= frame[FILL_SPAN_RIGHT])
            x = (int16_t)(x + 1);
        if (x > frame[FILL_SPAN_RIGHT])
            break;
        if (!push_seed(frame, x, y))
            return 0;
        while (get_emblem_pixel(sprite, x, y) == target && x <= frame[FILL_SPAN_RIGHT])
            x = (int16_t)(x + 1);
    }
    return 1;
}

/* $10AE6: a scan-line flood fill of the region of (x, y)'s colour with colour, within x_min..x_max and
 * y_min..y_max (included); nothing when (x, y) is that colour already. Each seed popped is widened to its run
 * (fill_emblem_span), then the runs of the old colour in the rows above and below it are pushed. The seeds live in
 * the original's frame layout (FILL_FRAME_WORDS); the release's longer list in spare_screen, which only holds something
 * while a dialog is open (save_editor_screen writes it before restore_editor_screen reads it) */
void flood_fill(uint8_t *sprite, int16_t x, int16_t y, int16_t x_min, int16_t y_min, int16_t x_max, int16_t y_max,
                int16_t colour)
{
#ifdef FMP_PINNED
    int16_t frame[FILL_FRAME_WORDS];
#else
    int16_t *frame = (int16_t *)spare_screen;    /* not 4 KB of stack or of BSS */
#endif
    uint16_t target = get_emblem_pixel(sprite, x, y);
    if (target == (uint16_t)colour)
        return;
    frame[FILL_SEED_COUNT] = 0;
    if (!push_seed(frame, x, y))
        return;
    while (frame[FILL_SEED_COUNT] != 0) {
        int16_t n = frame[FILL_SEED_COUNT];
        if (n < 0 || n > FILL_SEEDS_IN_FRAME)
            return;
        x = frame[FILL_SEED_COLUMNS + n];
        frame[FILL_SEED_COUNT] = (int16_t)(n - 1);
        y = frame[FILL_SEED_ROWS + n];
        if (get_emblem_pixel(sprite, x, y) != target)
            continue;
        int16_t start = x;
        while (get_emblem_pixel(sprite, x, y) == target && x <= x_max)
            x = (int16_t)(x + 1);
        frame[FILL_SPAN_RIGHT] = (int16_t)(x - 1);
        x = (int16_t)(start - 1);
        while (get_emblem_pixel(sprite, x, y) == target && x >= x_min)
            x = (int16_t)(x - 1);
        frame[FILL_SPAN_LEFT] = (int16_t)(x + 1);
        fill_emblem_span(sprite, frame[FILL_SPAN_LEFT], frame[FILL_SPAN_RIGHT], y, colour);
        if (y < y_max && !seed_row(frame, sprite, (int16_t)(y + 1), target))
            return;
        if (y > y_min && !seed_row(frame, sprite, (int16_t)(y - 1), target))
            return;
    }
}

/* $10998: flood_fill on the emblem (emblem_bank's sprite) from (x, y), within FILL_X_MIN..FILL_X_MAX and
 * FILL_Y_MIN..FILL_Y_MAX */
void flood_fill_emblem(int16_t x, int16_t y, int16_t colour)
{
    flood_fill(pak_entry(emblem_bank, 0), x, y, FILL_X_MIN, FILL_Y_MIN, FILL_X_MAX, FILL_Y_MAX, colour);
}

EMB_AT(0x1151e) const char game_disk_prompt[] = "INSERT FULL METAL PLANETE DISK";
EMB_AT(0x11354) const char save_disk_prompt[] = "INSERT SAVE GAME DISK";

/* $10ED4: the shown screen copied to spare_screen, before a dialog draws over it */
void save_editor_screen(void)
{
    copy_32000_bytes(editor_screen, spare_screen);
}

/* $10EEC: a VSync, then spare_screen's copy put back */
void restore_editor_screen(void)
{
    xbios_vsync();
    copy_32000_bytes(spare_screen, editor_screen);
}

/* $1136A: the pointer hidden and the screen saved; while game_disk_present answers prompt_while, text shown on the
 * screen on display (the editor draws on the one it shows: FULL.PRG's routine of the name draws on its back screen and
 * swaps), a release and then a press waited for, and the disk asked again; at last the screen put back. The waits as
 * scheduled polls of the original's reads (PROMPT_*_PC); 0 when the kit's cap ran out (the case is void) */
int editor_prompt_insert_disk(const char *text, int16_t prompt_while)
{
    set_mouse_hidden(1);
    xbios_vsync();
    save_editor_screen();
    while (game_disk_present() == prompt_while) {
        xbios_vsync();
        show_message(text);
        while (sched_poll8(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), EMB_SITE(PROMPT_RELEASE_BUTTONS_PC))
               || sched_poll8(LOW_MEMORY, ADDRESS_OF(&last_key), EMB_SITE(PROMPT_RELEASE_KEY_PC)))
            ;
        while (!sched_poll8(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), EMB_SITE(PROMPT_PRESS_BUTTONS_PC))
               && !sched_poll8(LOW_MEMORY, ADDRESS_OF(&last_key), EMB_SITE(PROMPT_PRESS_KEY_PC)))
            ;
    }
    restore_editor_screen();
    set_mouse_hidden(0);
    return 1;
}

/* $1150A: editor_prompt_insert_disk("INSERT FULL METAL PLANETE DISK") while the game disk is out: before going back */
int editor_prompt_game_disk(void)
{
#ifndef FMP_PINNED
    if (on_hard_disk()) {
        set_mouse_hidden(0);                     /* as the prompt's end: emblem_editor hid it, the menu wants it */
        return 1;
    }
#endif
    return editor_prompt_insert_disk(game_disk_prompt, PROMPT_WHILE_ABSENT);
}

/* $11340: editor_prompt_insert_disk("INSERT SAVE GAME DISK") while the game disk is in: before a save. The release asks
 * nothing on a hard disk (prompt_save_disk's fix, dialogs.c) */
int editor_prompt_save_disk(void)
{
#ifndef FMP_PINNED
    if (on_hard_disk())
        return 1;
#endif
    return editor_prompt_insert_disk(save_disk_prompt, PROMPT_WHILE_PRESENT);
}

/* $10FB4: 1, Esc quits at once (editor_loop goes on for 0: a confirmation left out) */
int16_t quit_confirmed(void)
{
    return 1;
}

EMB_AT(0x144e4) uint8_t plot_pixel_bits[PLOT_PATCH_BYTES] = {0x03, 0x90, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06};
EMB_AT(0x144f4) const uint8_t plot_colour_code[PLOT_TABLE_BYTES] = {
    0x03, 0x90, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0xd0, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0x90, 0x03, 0xe8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0xd0, 0x03, 0xe8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0x90, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xe8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0xd0, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xe8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0x90, 0x03, 0xe8, 0x00, 0x02, 0x03, 0xe8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0xd0, 0x03, 0xe8, 0x00, 0x02, 0x03, 0xe8, 0x00, 0x04, 0x03, 0xa8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0x90, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xe8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0xd0, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xe8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0x90, 0x03, 0xe8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xe8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0xd0, 0x03, 0xe8, 0x00, 0x02, 0x03, 0xa8, 0x00, 0x04, 0x03, 0xe8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0x90, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xe8, 0x00, 0x04, 0x03, 0xe8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0xd0, 0x03, 0xa8, 0x00, 0x02, 0x03, 0xe8, 0x00, 0x04, 0x03, 0xe8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0x90, 0x03, 0xe8, 0x00, 0x02, 0x03, 0xe8, 0x00, 0x04, 0x03, 0xe8, 0x00, 0x06, 0x4e, 0x71,
    0x03, 0xd0, 0x03, 0xe8, 0x00, 0x02, 0x03, 0xe8, 0x00, 0x04, 0x03, 0xe8, 0x00, 0x06};
EMB_AT(0x1575c) uint8_t *file_dta;

/* $14498: colour's (0-15) four bit instructions copied over plot_pixel_patched's (plot_pixel_bits) */
void set_plot_colour(int16_t colour)
{
    crt_memmove(plot_colour_code + (colour & (PLOT_COLOURS - 1)) * PLOT_COLOUR_ROW, plot_pixel_bits, PLOT_PATCH_BYTES);
}

/* $144B6: pixel (x, y) of screen_back in the colour set_plot_colour patched in: each plane's byte gets the pixel's bit
 * set or cleared as that plane's instruction says. The byte at the original's arithmetic: mulu (y unsigned), then the
 * group's word added as a word and the sum added to the screen sign-extended (adda.w) */
void plot_pixel_patched(int16_t x, int16_t y)
{
    int16_t offset = (int16_t)(uint16_t)((uint16_t)y * SCREEN_ROW_BYTES + ((uint16_t)(x & ~PIXEL_IN_GROUP) >> 1));
    uint8_t *byte = screen_back + offset + ((x & PIXEL_ODD_BYTE) ? 1 : 0);
    uint8_t bit = (uint8_t)(1 << (PIXEL_IN_BYTE - (x & PIXEL_IN_BYTE)));
    static const uint8_t opcode_at[SPRITE_PLANES] = {0, 2, 6, 10};   /* the word, then three longs (opcode, offset) */
    for (int16_t plane = 0; plane < SPRITE_PLANES; plane++) {
        if (plot_pixel_bits[opcode_at[plane] + 1] & PLOT_BSET_BIT)
            byte[2 * plane] |= bit;
        else
            byte[2 * plane] &= (uint8_t)~bit;
    }
}

/* $14880: the file's length (Fsfirst, then the DTA's d_length, its two words), FILE_NOT_FOUND when Fsfirst fails;
 * the DTA left in file_dta */
int32_t file_size(const char *name)
{
    if ((int16_t)gemdos_fsfirst(name, 0) < 0)
        return FILE_NOT_FOUND;
    file_dta = (uint8_t *)(uintptr_t)gemdos_fgetdta();
    return (int32_t)((uint32_t)be16(file_dta + DTA_LENGTH_HIGH) << 16 | be16(file_dta + DTA_LENGTH_LOW));
}

/* $11F42: the file read whole into a Malloc block of its length: the block; -1 when it is missing or empty, Fopen's
 * own answer when it will not open */
int32_t load_whole_file(const char *name)
{
    int32_t length = file_size(name);
    if (length <= 0)
        return -1;
    int32_t opened = gemdos_fopen(name, 0);
    if ((int16_t)opened < 0)
        return opened;
    int32_t buffer = gemdos_malloc((uint32_t)length);
    gemdos_fread((int16_t)opened, (void *)(uintptr_t)buffer, (uint32_t)length);
    gemdos_fclose((int16_t)opened);
    return buffer;
}

/* $11262: Fcreate, Fwrite of length bytes, Fclose: 0, or -1 when it will not create or the write fails. The original
 * takes a full disk's short write for a success and leaves the file open on a failure; the release wants every byte
 * written, closes the file, and deletes what a failure left of it */
int32_t save_whole_file(const char *name, const void *buffer, uint32_t length)
{
    int32_t created = gemdos_fcreate(name, 0);
    if ((int16_t)created < 0)
        return -1;
#ifdef FMP_PINNED
    if (gemdos_fwrite((int16_t)created, buffer, length) < 0)
        return -1;
    gemdos_fclose((int16_t)created);
    return 0;
#else
    int whole = gemdos_fwrite((int16_t)created, buffer, length) == (int32_t)length;
    if (gemdos_fclose((int16_t)created) >= 0 && whole)
        return 0;
    gemdos_fdelete(name);
    return -1;
#endif
}

/* the *.EMB dialogs' strings, where the original keeps them after each routine */
EMB_AT(0x10dd0) const char emblem_load_extension[] = "EMB";
EMB_AT(0x10dd4) const char emblem_load_pattern[] = "*.EMB";
EMB_AT(0x10dda) const char emblem_read_error[] = "READ ERROR";
EMB_AT(0x10ebe) const char emblem_save_extension[] = "EMB";
EMB_AT(0x10ec2) const char emblem_save_pattern[] = "*.EMB";
EMB_AT(0x10ec8) const char emblem_write_error[] = "WRITE ERROR";
EMB_AT(0x15610) char emblem_name[EMBLEM_NAME_BYTES];

/* the *.EMB dialogs' opening: the pointer hidden, the shown screen saved, a block Malloc'd for the selector's names
 * (load_emblem, save_emblem): returns the block */
static char *begin_emblem_dialog(void)
{
    set_mouse_hidden(1);
    xbios_vsync();
    save_editor_screen();
    return (char *)(uintptr_t)gemdos_malloc(SAVE_NAMES_BYTES);
}

/* ...and its close: the block freed, the pointer hidden (again), the screen put back */
static void end_emblem_dialog(char *names)
{
    gemdos_mfree(names);
    set_mouse_hidden(1);
    xbios_vsync();
    restore_editor_screen();
}

/* $10D26: the *.EMB file selector (not in save mode); the chosen file read whole into emblem_bank (load_file), READ
 * ERROR shown when it will not open. EMBLEM_FILE_FAILED then, else 0 (no file chosen too). The pointer is left hidden
 * (both of the original's calls hide it); editor_loop shows it again */
int16_t load_emblem(void)
{
    char *names = begin_emblem_dialog();
    const char *chosen = file_selector(EDITOR_DIALOG_COL8, EDITOR_DIALOG_Y, names, 0, emblem_load_extension, 0, 0, emblem_load_pattern);
    int16_t result = 0;
#ifdef FMP_PINNED
    if (chosen && !load_file(chosen, emblem_bank)) {
#else
    if (chosen && !load_emblem_bank(chosen, emblem_bank, EDITOR_BANK_BYTES)) {   /* a fix: only a file that fits */
#endif
        show_message_wait(emblem_read_error);
        result = EMBLEM_FILE_FAILED;
    }
    end_emblem_dialog(names);
    return result;
}

/* $10DE6: the save disk asked for, then the *.EMB file selector in save mode; emblem_name copied after the emblem
 * (whether a file was chosen or not), and the emblem file (EMBLEM_SAVE_BYTES) written to the chosen one, WRITE ERROR
 * shown when that fails (save_whole_file's low word, as the original tests it). EMBLEM_FILE_FAILED then, else 0; the
 * pointer shown at last */
int16_t save_emblem(void)
{
    editor_prompt_save_disk();
    char *names = begin_emblem_dialog();
    const char *chosen = file_selector(EDITOR_DIALOG_COL8, EDITOR_DIALOG_Y, names, 1, emblem_save_extension, 0, 0, emblem_save_pattern);
    int16_t result = 0;
    crt_memmove((const uint8_t *)emblem_name, emblem_bank + EMBLEM_UNDO_BYTES, EMBLEM_NAME_BYTES);
    if (chosen && (int16_t)save_whole_file(chosen, emblem_bank, EMBLEM_SAVE_BYTES)) {
        show_message_wait(emblem_write_error);
        result = EMBLEM_FILE_FAILED;
    }
    end_emblem_dialog(names);
    set_mouse_hidden(0);
    return result;
}

/* ---- editor_loop ($1002A) ---- */
EMB_AT(0x14ca4) const int16_t editor_buttons[EDITOR_BUTTON_ENTRIES][RECT_ENTRY_WORDS] = {
    {EDITOR_QUIT, 23, 46, 168, 190},       {EDITOR_LOAD, 63, 86, 168, 189},       {EDITOR_SAVE, 159, 182, 168, 190},
    {EDITOR_PALETTE, 227, 311, 141, 191},  {EDITOR_FILL_TOOL, 87, 110, 168, 189}, {EDITOR_PEN, 111, 134, 168, 189},
    {EDITOR_GRID, 69, 178, 6, 134},        {EDITOR_COPY_STOCK, 238, 270, 20, 50}, {EDITOR_UNDO, 135, 158, 168, 189},
    {EDITOR_PREVIOUS_STOCK, 211, 238, 19, 50}, {EDITOR_NEXT_STOCK, 270, 300, 19, 50}, {EDITOR_CLEAR, 199, 214, 173, 187},
    {EDITOR_NAME, 62, 189, 153, 163},      {RECT_NONE, 0, 0, 0, 0}};
EMB_AT(0x15714) int16_t fill_tool;
EMB_AT(0x1572e) int16_t stock_emblem_index;

/* F1..F10: the command each picks */
static const int8_t function_key_command[FUNCTION_KEYS] = {
    EDITOR_PREVIOUS_STOCK, EDITOR_NEXT_STOCK, EDITOR_COPY_STOCK, EDITOR_LOAD, EDITOR_FILL_TOOL, EDITOR_PEN, EDITOR_UNDO,
    EDITOR_SAVE, EDITOR_CLEAR, EDITOR_NAME};

/* a tool button's frame (load, save, fill, pen: the same height and width) in BUTTON_ON or BUTTON_OFF */
static void frame_button(int16_t x, int16_t colour)
{
    draw_rect(x, BUTTON_FRAME_Y0, (int16_t)(x + BUTTON_FRAME_WIDTH), BUTTON_FRAME_Y1, colour);
}

/* the emblem drawn at actual size and zoomed (draw_zoom_grid) */
static void show_emblem(void)
{
    draw_sprite(0, EMBLEM_VIEW_X0, EMBLEM_VIEW_Y0, screen_back, emblem_bank);
    draw_zoom_grid(editor_buttons[EDITOR_GRID][RECT_X_MIN_WORD], editor_buttons[EDITOR_GRID][RECT_Y_MIN_WORD]);
}

/* ...its actual-size view cleared first */
static void redraw_emblem(void)
{
    fill_rect(EMBLEM_VIEW_X0, EMBLEM_VIEW_Y0, EMBLEM_VIEW_X1, EMBLEM_VIEW_Y1, 0);
    show_emblem();
}

/* the stock emblem stock_emblem_index names, over its cleared view */
static void draw_stock_emblem(void)
{
    fill_rect(STOCK_VIEW_X0, STOCK_VIEW_Y0, STOCK_VIEW_X1, STOCK_VIEW_Y1, 0);
    draw_sprite(stock_emblem_index, STOCK_VIEW_X0, STOCK_VIEW_Y0, screen_back, emblem_choice_sprites);
}

/* ...the pointer hidden meanwhile */
static void show_stock_emblem(void)
{
    set_mouse_hidden(1);
    draw_stock_emblem();
    set_mouse_hidden(0);
}

/* the name field cleared and emblem_name centred in it (the original's word arithmetic: the length's pixels taken from
 * the field's width as a word, halved signed), the pointer shown, then the input let go; 0 when the kit's cap ran out */
static int show_emblem_name(void)
{
    fill_rect(NAME_FIELD_X0, NAME_FIELD_Y0, NAME_FIELD_X1, NAME_FIELD_Y1, NAME_FIELD_PAPER);
    int16_t length = (int16_t)crt_strlen(emblem_name);
    int16_t x = (int16_t)((int16_t)(NAME_FIELD_WIDTH - (int16_t)(length << CELL_SHIFT)) / 2 + NAME_FIELD_X0);
    set_text_colours(NAME_FIELD_INK, NAME_FIELD_PAPER);
    print_one(x, NAME_TEXT_Y, "%s", emblem_name);
    set_mouse_hidden(0);
    return input_released_polled();
}

/* the zoomed grid under the pointer (x, y), the grid button's rect: the emblem's pixel (the cell, clamped to the grid,
 * then EMBLEM_LEFT / EMBLEM_TOP on), filled from (fill tool) or set to colour with the pen -- in the emblem, its
 * actual-size view (plot_pixel_patched) and its zoomed cell -- and while the left button or Space stays down, set
 * again wherever the pointer moves on the grid. The polls of the drag at PEN_DRAG_PC; 0 when the kit's cap ran out */
static int draw_on_grid(int16_t x, int16_t y, const int16_t *rect, int16_t colour)
{
    for (;;) {
        int16_t column = (int16_t)((int16_t)(x - rect[RECT_X_MIN_WORD]) / GRID_CELL_PITCH);
        int16_t row = (int16_t)((int16_t)(y - rect[RECT_Y_MIN_WORD]) / GRID_CELL_PITCH);
        if (column >= GRID_COLUMNS)
            column = GRID_COLUMNS - 1;
        if (row >= GRID_ROWS)
            row = GRID_ROWS - 1;
        if (column < 0)
            column = 0;
        if (row < 0)
            row = 0;
        column = (int16_t)(column + EMBLEM_LEFT);
        row = (int16_t)(row + EMBLEM_TOP);
        if (fill_tool) {
            set_mouse_hidden(1);
            flood_fill_emblem(column, row, colour);
            redraw_emblem();
            set_mouse_hidden(0);
            return 1;
        }
        set_mouse_hidden(1);
        plot_emblem_pixel(column, row, colour);
        set_plot_colour(colour);
        /* the original pushes the colour too, a third word plot_pixel_patched never reads (set_plot_colour has it) */
        plot_pixel_patched((int16_t)(column + EMBLEM_VIEW_X0), (int16_t)(row + EMBLEM_VIEW_Y0));
        draw_grid_cell((int16_t)((column - EMBLEM_LEFT) * GRID_CELL_PITCH + rect[RECT_X_MIN_WORD]),
                       (int16_t)((row - EMBLEM_TOP) * GRID_CELL_PITCH + rect[RECT_Y_MIN_WORD]), colour);
        set_mouse_hidden(0);
        int16_t moved_x, moved_y;
        do {
            uint16_t buttons;
            if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), EMB_SITE(PEN_DRAG_PC), &buttons))
                return 0;
            if (buttons >> 8 != EDITOR_LEFT_BUTTON && last_key != SCANCODE_SPACE)
                return 1;
            moved_x = mouse_x;
            moved_y = mouse_y;
        } while (find_rect_at(moved_x, moved_y, editor_buttons[0]) != EDITOR_GRID || (moved_x == x && moved_y == y));
        x = moved_x;
        y = moved_y;
    }
}

/* $1002A: the editor's command loop, drawing on the screen shown (screen_back pointed at it: editor_screen; the other,
 * spare_screen, keeps a copy behind the dialogs). Each pass reads the pointer and the key (the scheduled poll at
 * EDITOR_PASS_PC): Esc, a function key (function_key_command) or, with Space or the left button, the button under the
 * pointer (editor_buttons) picks a command. The colour (1..15, the palette's) starts at EDITOR_START_COLOUR. Returns
 * when quit_confirmed says so -- with screen_back still the shown screen: the original's restore of it ($1084A) sits
 * after a loop whose flag is never cleared -- or when the kit's cap ran out */
void editor_loop(void)
{
    int16_t colour = EDITOR_START_COLOUR;
    fill_tool = 0;
    editor_screen = screen_front;
    spare_screen = screen_back;
    screen_back = screen_front;
    xbios_vsync();
    xbios_vsync();
    set_mouse_hidden(0);
    xbios_vsync();
    for (;;) {
        uint16_t pointer_x;
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_x), EMB_SITE(EDITOR_PASS_PC), &pointer_x))
            return;
        int16_t x = (int16_t)pointer_x, y = mouse_y;
        uint8_t key = last_key;
        int16_t command;
        if (key == SCANCODE_ESC)
            command = EDITOR_QUIT;
        else if (key >= SCANCODE_F1 && key < SCANCODE_F1 + FUNCTION_KEYS)
            command = function_key_command[key - SCANCODE_F1];
        else if (key == SCANCODE_SPACE || mouse_buttons == EDITOR_LEFT_BUTTON)
            command = find_rect_at(x, y, editor_buttons[0]);
        else
            continue;
        int released = 1;
        switch (command) {
        case EDITOR_QUIT:
            if (quit_confirmed())
                return;
            break;
        case EDITOR_SAVE:
            set_mouse_hidden(1);
            frame_button(SAVE_FRAME_X, BUTTON_ON);
            save_emblem();
            frame_button(SAVE_FRAME_X, BUTTON_OFF);
            released = input_released_polled();
            break;
        case EDITOR_LOAD:
            save_undo();
            set_mouse_hidden(1);
            frame_button(LOAD_FRAME_X, BUTTON_ON);
            if (load_emblem() != EMBLEM_FILE_FAILED) {
                save_undo();                 /* the emblem read: undo_bank's copy, put back below */
                crt_memmove(emblem_bank + EMBLEM_UNDO_BYTES, (uint8_t *)emblem_name, EMBLEM_NAME_BYTES);
            }
            set_mouse_hidden(1);
            restore_undo();
            redraw_emblem();
            frame_button(LOAD_FRAME_X, BUTTON_OFF);
            released = show_emblem_name();
            break;
        case EDITOR_FILL_TOOL:
            if (!fill_tool) {
                set_mouse_hidden(1);
                frame_button(PEN_FRAME_X, BUTTON_OFF);
                frame_button(FILL_FRAME_X, BUTTON_ON);
                fill_tool = 1;
                set_mouse_hidden(0);
                released = input_released_polled();
            }
            break;
        case EDITOR_PEN:
            if (fill_tool == 1) {
                set_mouse_hidden(1);
                frame_button(FILL_FRAME_X, BUTTON_OFF);
                frame_button(PEN_FRAME_X, BUTTON_ON);
                fill_tool = 0;
                set_mouse_hidden(0);
                released = input_released_polled();
            }
            break;
        case EDITOR_PALETTE: {
            const int16_t *palette = editor_buttons[EDITOR_PALETTE], *clear = editor_buttons[EDITOR_CLEAR];
            int16_t swatch_x = (int16_t)((int16_t)(x - palette[RECT_X_MIN_WORD]) / PALETTE_SWATCH);
            int16_t swatch_y = (int16_t)((int16_t)(y - palette[RECT_Y_MIN_WORD]) / PALETTE_SWATCH);
            colour = (int16_t)(swatch_y * PALETTE_COLUMNS + swatch_x + 1);
            if (colour > PALETTE_LAST)
                colour = PALETTE_LAST;
            if (colour < 1)
                colour = 1;
            fill_rect(clear[RECT_X_MIN_WORD], clear[RECT_Y_MIN_WORD], clear[RECT_X_MAX_WORD], clear[RECT_Y_MAX_WORD], colour);
            released = input_released_polled();
            break;
        }
        case EDITOR_GRID:
            save_undo();
            released = draw_on_grid(x, y, editor_buttons[EDITOR_GRID], colour) && input_released_polled();
            break;
        case EDITOR_UNDO:                    /* no release waited for: held, it undoes again (the same) */
            restore_undo();
            set_mouse_hidden(1);
            redraw_emblem();
            set_mouse_hidden(0);
            break;
        case EDITOR_NEXT_STOCK:
            if (stock_emblem_index < STOCK_EMBLEMS - 1) {
                stock_emblem_index++;
                show_stock_emblem();
            }
            released = input_released_polled();
            break;
        case EDITOR_PREVIOUS_STOCK:
            if (stock_emblem_index > 0) {
                stock_emblem_index--;
                show_stock_emblem();
            }
            released = input_released_polled();
            break;
        case EDITOR_COPY_STOCK: {
            save_undo();
            uint8_t *emblem = pak_entry(emblem_bank, 0);
            copy_sprite(pak_entry(emblem_choice_sprites, stock_emblem_index), emblem);
            set_mouse_hidden(1);
            redraw_emblem();
            set_mouse_hidden(0);
            released = input_released_polled();
            break;
        }
        case EDITOR_CLEAR:
            save_undo();
            set_mouse_hidden(1);
            fill_emblem(colour);
            show_emblem();
            set_mouse_hidden(0);
            released = input_released_polled();
            break;
        case EDITOR_NAME:
            set_mouse_hidden(1);
            fill_rect(NAME_FIELD_X0, NAME_FIELD_Y0, NAME_FIELD_X1, NAME_FIELD_Y1, NAME_FIELD_PAPER);
            input_text_field(emblem_name, NAME_FIELD_COL8, NAME_TEXT_Y, EMBLEM_NAME_LENGTH);
            released = show_emblem_name();
            break;
        default:                             /* RECT_NONE: nothing under the pointer */
            break;
        }
        if (!released)
            return;
    }
}

/* ---- the editor in FULL.PRG (STATUS.md, "The editor in FULL.PRG -- steps 4 and 5") ---- */
/* EMBLEMES.TOS's main ($10FBE) run in-process: the release build's main menu calls it where the pinned builds Pexec
 * EMBLEMES.TOS (run_emblemes). Left out, the game's own being set up already: the text cursor, the screens, the IKBD
 * driver (mode 3, the arrow keys' table: the editor's at $14D50 holds the same words), the pointer, the font's glyphs,
 * cadre.pak, and the keyboard layout TRAP #6 handed the child; and at the end the teardown and Pterm. Then, as main:
 * fmpalet's picture (a Degas file: its palette, its pixels) on the back screen, emblemes.spr and dir.spr loaded, a
 * new emblem -- the first stock one, its pixels cleared, its name empty -- and its copy for undo, the emblem, the stock
 * one, the grid and the pen's frame drawn, fmpalet's palette, the screens swapped; editor_loop; the game disk asked
 * for again (the editor's own prompt, on the screen shown). Added for the game: the input that picked the editor let go
 * first (the original, loaded from disk by Pexec meanwhile, never saw it; in-process editor_loop's first pass would
 * take a held F4 or a held click for a command: Hatari's check did), and the input that left it let go last (the
 * menu's loop takes a held click or Return for a choice: the editor's quit button lies over the menu's first, the intro
 * and a new game -- the in-process form of the original's stale F4, whose menu re-ran the editor), the back screen
 * handed back (editor_loop
 * never restores it: STATUS.md, step 1), and everything loaded or allocated here freed, dir_sprites and
 * emblem_choice_sprites back as they were; and a missing fmpalet.pak, emblemes.spr or dir.spr ends it at once, all
 * freed (under Pexec only the child died; in-process the game would). The menu then redraws itself and its palette
 * (draw_main_menu). */
static const char editor_palette_pak[] = "fmpalet";      /* load_pak_resource adds .PAK */
static const char editor_choices_file[] = "emblemes.spr";
static const char editor_dir_file[] = "dir.spr";

/* what emblem_editor loaded freed (load_pak_resource's 0 and load_whole_file's negative answers skipped) */
static void free_editor_files(uint8_t *palette_block, int32_t choices, int32_t directory)
{
    if (directory > 0)
        gemdos_mfree((void *)(uintptr_t)directory);
    if (choices > 0)
        gemdos_mfree((void *)(uintptr_t)choices);
    if (palette_block)
        gemdos_mfree(palette_block);
}

void emblem_editor(void)
{
    uint8_t *entries[EDITOR_PAK_ENTRIES];
    uint8_t *palette_block = load_pak_resource(editor_palette_pak, entries);
    int32_t choices = load_whole_file(editor_choices_file), directory = load_whole_file(editor_dir_file);
    if (!palette_block || choices <= 0 || directory <= 0) {   /* a file missing: no editor (the original's child died) */
        free_editor_files(palette_block, choices, directory);
        return;
    }
    uint8_t *picture = entries[0];
    uint8_t *game_dir_sprites = dir_sprites, *game_choice_sprites = emblem_choice_sprites;
    emblem_choice_sprites = (uint8_t *)(uintptr_t)choices;
    dir_sprites = (uint8_t *)(uintptr_t)directory;
    stock_emblem_index = 0;
    emblem_bank = (uint8_t *)(uintptr_t)gemdos_malloc(EDITOR_BANK_BYTES);
    crt_memset(emblem_bank, EDITOR_BANK_BYTES, 0);
    emblem_bank[BANK_FIRST_OFFSET_LOW] = BANK_FIRST_SPRITE;
    emblem_bank[BANK_FIRST_SPRITE + SPRITE_GROUPS_BYTE] = EMBLEM_SPRITE_GROUPS;
    emblem_bank[BANK_FIRST_SPRITE + SPRITE_ROWS_BYTE] = NEW_EMBLEM_ROWS;
    emblem_name[0] = 0;
    undo_bank = (uint8_t *)(uintptr_t)gemdos_malloc(EDITOR_BANK_BYTES);
    uint8_t *emblem = pak_entry(emblem_bank, 0);
    copy_sprite(pak_entry(emblem_choice_sprites, stock_emblem_index), emblem);
    fill_emblem(0);
    save_undo();
    copy_32000_bytes(picture + DEGAS_PIXELS, screen_back);
    redraw_emblem();
    draw_stock_emblem();
    frame_button(PEN_FRAME_X, BUTTON_ON);
    xbios_setpalette(picture + DEGAS_PALETTE);
    swap_screens();
    wait_input_released();                       /* the menu's key or click let go: its loop would take it for a command */
    editor_loop();
    set_mouse_hidden(1);
    xbios_vsync();
    editor_prompt_game_disk();
    wait_input_released();                       /* ...and the one that left it: the menu would take it for a choice */
    screen_back = spare_screen;
    gemdos_mfree(undo_bank);
    gemdos_mfree(emblem_bank);
    free_editor_files(palette_block, choices, directory);
    dir_sprites = game_dir_sprites;
    emblem_choice_sprites = game_choice_sprites;
}
