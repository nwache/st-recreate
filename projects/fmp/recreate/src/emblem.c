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
 * does: seed 50's column has just overwritten the count); 0 when a store would reach past the frame */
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
 * the original's frame layout (FILL_FRAME_WORDS) */
void flood_fill(uint8_t *sprite, int16_t x, int16_t y, int16_t x_min, int16_t y_min, int16_t x_max, int16_t y_max,
                int16_t colour)
{
    int16_t frame[FILL_FRAME_WORDS];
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
    return editor_prompt_insert_disk(game_disk_prompt, PROMPT_WHILE_ABSENT);
}

/* $11340: editor_prompt_insert_disk("INSERT SAVE GAME DISK") while the game disk is in: before a save */
int editor_prompt_save_disk(void)
{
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

/* $11262: Fcreate, Fwrite of length bytes, Fclose: 0, or -1 when it will not create or the write fails */
int32_t save_whole_file(const char *name, const void *buffer, uint32_t length)
{
    int32_t created = gemdos_fcreate(name, 0);
    if ((int16_t)created < 0)
        return -1;
    if (gemdos_fwrite((int16_t)created, buffer, length) < 0)
        return -1;
    gemdos_fclose((int16_t)created);
    return 0;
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
    if (chosen && !load_file(chosen, emblem_bank)) {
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
