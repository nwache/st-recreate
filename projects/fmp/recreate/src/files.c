/* files module: the file selector and its helpers, verified against the original on the target (make test;
 * gen_batch22.py and the dialog batches). Native (batch 144): the key table, the selector's rectangle template, the
 * name buffers and the two dialog pointers are defined here, pinned (include/fmp_at.h). */
#include "machine.h"
#include "fmp_at.h"
#include "crt0.h"
#include "gfx.h"
#include "text.h"
#include "misc.h"
#include "sched.h"
#include "tos.h"
#include "cursor.h"
#include "ikbd.h"
#include "menu.h"
#include "board_view.h"
#include "screen.h"
#include "ste.h"
#include "emblem.h"                      /* file_size (the release's checked emblem load) */

/* per scancode, its character in the keyboard's layout (120 of them, up to the template below; a scancode past 119
 * would read the template, as the original's) */
FMP_AT(0x29d54) const uint8_t key_ascii[KEY_ASCII_CODES] = {
    0, 1, 49, 50, 51, 52, 53, 54, 55, 56, 57, 48, 0, 45, 8, 0, 65, 90, 69, 82,
    84, 89, 85, 73, 79, 80, 0, 0, 13, 0, 81, 83, 68, 70, 71, 72, 74, 75, 76, 77,
    0, 0, 0, 0, 87, 88, 67, 86, 66, 78, 0, 0, 0, 0, 0, 0, 0, 32, 0, 241,
    242, 243, 244, 245, 246, 247, 248, 249, 250, 0, 0, 0, 0, 0, 45, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 55, 56, 57, 52, 53, 54, 49, 50, 51, 48, 46, 13, 0, 0, 0, 0, 0,
};
/* the selector's buttons, {id, x0, x1, y0, y1} relative to its window's corner */
FMP_AT(0x29dcc) const int16_t selector_rect_template[SELECTOR_RECTS][RECT_ENTRY_WORDS] = {
    {0, 16, 80, 6, 13}, {1, 16, 80, 14, 21}, {2, 16, 80, 22, 29}, {3, 16, 80, 29, 37},
    {8, 80, 97, 9, 17}, {9, 80, 97, 29, 37}, {10, 80, 97, 38, 49}, {11, 16, 80, 43, 51},
};
FMP_AT(0x2a8d0) char stripped_name[FILE_NAME_BYTES];
FMP_AT(0x2a924) char selector_typed_name[SELECTOR_FIELD_LEN + 1];
FMP_AT(0x2ad4a) uint8_t *dir_sprites;
FMP_AT(0x2bae8) uint8_t *emblem_file_buffer;
/* the emblem files' extension and search pattern, pinned in TEXT: the DTA keeps the pattern's address (disk.c's too) */
FMP_AT(0x1e34c) const char emblem_extension[] = "EMB";
FMP_AT(0x1e350) const char emblem_pattern[] = "*.EMB";

/* ---- choose_emblem_file ($1E28A) ---- */
/* the disk dialogs' opening (save_or_load_dialog, choose_emblem_file): the pointer hidden, the front screen kept on the
 * back one, a block Malloc'd for the selector's names; the block back */
char *begin_file_dialog(void)
{
    set_mouse_hidden(1);
    xbios_vsync();
    copy_32000_bytes(screen_front, screen_back);
    return (char *)(uintptr_t)gemdos_malloc(SAVE_NAMES_BYTES);
}

#define EMBLEM_DIALOG_COL8  0x16                 /* file_selector's window: cell column, row */
#define EMBLEM_DIALOG_Y     0x18
#define EMBLEM_LOAD_FAILED  (-1)

#ifndef FMP_PINNED
/* A FIX OF THE ORIGINAL, in the release build only (README "Fixes of the original"; STATUS.md, "Known bugs fixed", 4
 * and 5). The original reads a chosen *.EMB file whole into its block (emblem_file_buffer's 0x240 bytes here, the
 * editor's 600-byte emblem_bank) and then trusts it: a longer file writes past the block, and the emblem's own header
 * -- the bank's first long, its sprite's offset, then the sprite's width in groups and its height -- sizes every later
 * pixel access and copy_sprite's copy, so a file of the right length with a wrong header writes as far. Here the file
 * is read only when it fits, into a scratch block, and copied over the real one only when it is an emblem bank as the
 * game and the editor make them, holding every row its header declares; else the block is left as it was (a later
 * cancel on the set-up screen still copies the last good emblem, as the original would) and the answer is 0. */
static int emblem_bank_valid(const uint8_t *bank, int32_t length)
{
    const uint8_t *sprite = bank + EMBLEM_FILE_FIRST;
    int32_t rows = sprite[SPRITE_ROWS_BYTE];
    return be32(bank) == EMBLEM_FILE_FIRST && sprite[SPRITE_GROUPS_BYTE] == EMBLEM_SPRITE_GROUPS
        && rows >= EMBLEM_ROWS_MIN && rows <= EMBLEM_ROWS_MAX
        && length >= EMBLEM_FILE_FIRST + SPRITE_HEADER_BYTES + EMBLEM_SPRITE_GROUPS * rows * SPRITE_GROUP_BYTES;
}

int load_emblem_bank(const char *name, uint8_t *block, uint32_t room)
{
    static uint8_t scratch[EMBLEM_BLOCK_MAX];
    int32_t length = file_size(name);
    if (length <= 0 || (uint32_t)length > room || room > sizeof scratch || !load_file(name, scratch)
        || !emblem_bank_valid(scratch, length))
        return 0;
    crt_memmove(scratch, block, (uint16_t)length);
    return 1;
}
#endif

/* $1E28A: set-up's "load emblem": the file selector over *.EMB (not in save mode), the front screen kept on the back
 * one; the chosen file loaded into emblem_file_buffer's block, READ ERROR shown when nothing was read. 0 (cancelled
 * too), or -1 on that failure. The names' block is Malloc'd for the selector and freed. */
int16_t choose_emblem_file(void)
{
    char *names = begin_file_dialog();
    const char *chosen = file_selector(EMBLEM_DIALOG_COL8, EMBLEM_DIALOG_Y, names, 0, emblem_extension, 0, 0, emblem_pattern);
    int16_t result = 0;
#ifdef FMP_PINNED
    if (chosen && !load_file(chosen, emblem_file_buffer)) {
#else
    if (chosen && !load_emblem_bank(chosen, emblem_file_buffer, EMBLEM_FILE_BYTES)) {
#endif
        show_message_wait("READ ERROR");
        result = EMBLEM_LOAD_FAILED;
    }
    gemdos_mfree(names);
    copy_32000_bytes(screen_back, screen_front);
    set_mouse_hidden(0);
    xbios_vsync();
    return result;
}

/* gprintf on the back screen with one long argument: `format` (a C string) at (x, y) */
void print_one(int16_t x, int16_t y, const char *format, const void *argument)
{
    const void *args[] = {argument};
    gprintf(x, y, screen_back, format, args);
}

/* $1E362: the name centred in the selector's title bar (gprintf "%s"); nothing for an empty name */
void draw_file_title(const char *name)
{
    int16_t length = (int16_t)crt_strlen(name);
    if (!length)
        return;
    int16_t x = (int16_t)((int16_t)(TITLE_WIDTH - (int16_t)(length << CELL_SHIFT)) / 2 + TITLE_X0);
    fill_rect(TITLE_X0, TITLE_Y0, TITLE_X1, TITLE_Y1, TITLE_COLOUR);
    print_one(x, TITLE_Y0, "%s", name);
}

/* $1EA5C: text opaque in ink on paper from column col (gprintf "%N%s") */
void draw_blank_field(int16_t col, int16_t y, int16_t ink, int16_t paper, const char *text)
{
    set_text_colours(ink, paper);
    print_one((int16_t)(col << CELL_SHIFT), y, "%N%s", text);
}

/* $1E3D6: name up to its '.' (or NUL) into stripped_name -- "sansnom" when that leaves nothing -- then '.' and the
 * extension; stripped_name back */
char *strip_extension(const char *name, const char *extension)
{
    char *out = stripped_name;
    stripped_name[0] = 0;
    for (; *name != EXTENSION_DOT && *name; name++)
        *out++ = *name;
    if (!stripped_name[0]) {
        crt_strcpy(stripped_name, "sansnom");
        out = stripped_name + UNNAMED_FILE_LENGTH;
    }
    *out++ = EXTENSION_DOT;
    crt_strcpy(out, extension);
    return stripped_name;
}

/* the name slot `chosen` picks (the original's muls keeps the low word of the product, sign-extended) */
static char *name_slot(char *names, int16_t chosen)
{
    return names + (int16_t)(chosen * SAVE_NAME_SLOT);
}

/* $1E4E8: four rows from name `first`, each blanked with dots, then its name drawn while it is <= last */
void draw_file_list_page(int16_t col, int16_t y, int16_t first, int16_t last, char *names)
{
    for (int16_t n = first; n < (int16_t)(first + FILE_LIST_ROWS); n++, y = (int16_t)(y + FILE_LIST_ROW_STEP)) {
        draw_blank_field(col, y, FILE_LIST_INK, FILE_LIST_PAPER, "........");
        if (n <= last)
            draw_text_cells(col, y, FILE_LIST_INK, FILE_LIST_PAPER, name_slot(names, n));
    }
}

/* input_text_field's three waits on last_key (the IKBD interrupt writes it), each at the instruction that re-reads it:
 * for a key, for Esc's release, for any other key's release */
#define KEY_DOWN_WAIT_PC    0x1eb22u
#define ESC_UP_WAIT_PC      0x1eb32u
#define KEY_UP_WAIT_PC      0x1ec1au

static int field_char(uint16_t ch)
{
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == ' ';
}

/* the cursor cell: the character at the end of a full field, else a dot after the text */
static void draw_field_cursor(int16_t col, int16_t y, int16_t last, uint16_t ch)
{
    set_text_colours(FIELD_CURSOR_INK, FIELD_CURSOR_PAPER);
    draw_char_at((int16_t)((int16_t)(col + last) << CELL_SHIFT), y, screen_back, (int16_t)ch);
}

#ifdef FMP_STE
#define input_text_field text_field_typed        /* the body; input_text_field below marks the keys as typing */
#endif
/* $1EAAE: up to max_len characters typed into a dot-filled field at (col, y): digits, letters and space go in while
 * there is room, Backspace takes the last back, Return ends it (the text cut at its first dot) and Esc (once released)
 * gives up with 0; after each other key, its release. 1 when the text is not empty. Each wait polls last_key through
 * the kit's scheduled-write model; a case whose schedule runs out is void (0). */
int16_t input_text_field(char *buffer, int16_t col, int16_t y, int16_t max_len)
{
    crt_memset((uint8_t *)buffer, (uint16_t)max_len, FIELD_DOT);
    buffer[max_len] = 0;
    draw_blank_field(col, y, FILE_LIST_INK, FILE_LIST_PAPER, buffer);
    draw_field_cursor(col, y, 0, FIELD_DOT);
    int16_t len = 0;
    for (;;) {
        uint16_t key;
        do
            if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&last_key), KEY_DOWN_WAIT_PC, &key))
                return 0;
        while (!(key >> 8));                     /* last_key is the word's high byte */
        if (last_key == SCANCODE_ESC) {
            sched_wait8(LOW_MEMORY, ADDRESS_OF(&last_key), 0, ESC_UP_WAIT_PC);
            return 0;
        }
        uint16_t ch = key_ascii[last_key];
        int changed = 0;
        if (field_char(ch)) {
            if (len < max_len)
                buffer[len++] = (char)ch, changed = 1;
        } else if (ch == '\b' && len > 0) {
            buffer[--len] = FIELD_DOT, changed = 1;
        }
        if (changed) {
            draw_blank_field(col, y, FILE_LIST_INK, FILE_LIST_PAPER, buffer);
            int full = len == max_len;
            ch = full ? (uint8_t)buffer[max_len - 1] : FIELD_DOT;   /* the Return test below reads this one */
            draw_field_cursor(col, y, full ? (int16_t)(max_len - 1) : len, ch);
        }
        if (ch == '\r')
            break;
        if (!sched_wait8(LOW_MEMORY, ADDRESS_OF(&last_key), 0, KEY_UP_WAIT_PC))
            return 0;
    }
    for (int16_t n = 0; n < max_len; n++)
        if (buffer[n] == FIELD_DOT) {
            buffer[n] = 0;
            break;
        }
    return buffer[0] != 0;
}
#ifdef FMP_STE
#undef input_text_field
/* the release build's: the STE's keys (V, C, X) are letters while a field types (include/ste.h) */
int16_t input_text_field(char *buffer, int16_t col, int16_t y, int16_t max_len)
{
    ste_typing = 1;
    int16_t typed = text_field_typed(buffer, col, y, max_len);
    ste_typing = 0;
    return typed;
}
#endif

/* $1E44A: the names `pattern` matches (Fsfirst / Fsnext, attribute `attr`) into SAVE_NAME_SLOT-byte slots at `names`,
 * the whole SAVE_NAMES_BYTES cleared first; each name copied from the DTA up to its NUL (not bounded by the slot). The
 * count. The original lists every match, past the area's end from the 231st; the release stops at SAVE_NAMES_MAX. */
int16_t list_save_files(int16_t attr, const char *pattern, char *names)
{
    const char *dta = (const char *)(uintptr_t)gemdos_fgetdta();
    int16_t status = (int16_t)gemdos_fsfirst(pattern, attr);
    for (int16_t n = 0; n < SAVE_NAMES_BYTES; n++)
        names[n] = 0;
    int16_t count = 0;
    for (; !status; names += SAVE_NAME_SLOT) {
#ifndef FMP_PINNED
        if (count == SAVE_NAMES_MAX)
            break;
#endif
        count++;
        char *to = names;
        const char *from = dta + DTA_NAME;
        while (*from)
            *to++ = *from++;
        *to = 0;
        status = (int16_t)gemdos_fsnext();
    }
    return count;
}

/* ---- file_selector ($1E55E) ---- */
#define SELECTOR_RECTS_BYTES (SELECTOR_RECTS * RECT_ENTRY_BYTES + 2)
#define SELECTOR_LIST_COLS  2                    /* the list's cell column inside the window ... */
#define SELECTOR_LIST_DY    5                    /* ... and its row */
#define SELECTOR_FIELD_DY   0x27                 /* the name field, below the list */
#define SELECTOR_CLICK      2                    /* mouse_buttons: the left button alone */
#define SELECTOR_SAVE_MODE  1                    /* file_selector's mode: 1 = saving, a name may be typed */
#define TYPED_NAME_INK      5
#define TYPED_NAME_PAPER    4
/* the buttons: the list's rows (find_rect_at ids 0-3, F1-F4), a page up / down (8 and keypad +, 9 and keypad -), cancel
 * (10, Backspace), type a name (11, F5), OK (12: Return or Enter, no rectangle); ids 4-7 do nothing */
enum { BUTTON_PAGE_UP = 8, BUTTON_PAGE_DOWN, BUTTON_CANCEL, BUTTON_TYPE_NAME, BUTTON_OK };
#define SCANCODE_BACKSPACE  0x0e
#define SCANCODE_F1         0x3b                 /* F1-F4: the rows ... */
#define SCANCODE_F5         0x3f
#define SCANCODE_F10        0x44                 /* list the files again */
#define SCANCODE_KP_MINUS   0x4a
#define SCANCODE_KP_PLUS    0x4e
/* the waits, each at the instruction that reads its byte: the loop's key and button reads, the button's release */
#define SELECTOR_KEY_PC     0x1e650u
#define SELECTOR_CLICK_PC   0x1e750u
#define SELECTOR_RELEASE_PC 0x1e986u
#define SELECTOR_TYPE_RELEASE_PC 0x1e8fcu

/* the button a key stands for, or RECT_NONE */
static int16_t selector_key_button(uint8_t key)
{
    switch (key) {
    case SCANCODE_F1: case SCANCODE_F1 + 1: case SCANCODE_F1 + 2: case SCANCODE_F1 + 3:
        return (int16_t)(key - SCANCODE_F1);
    case SCANCODE_KP_PLUS:   return BUTTON_PAGE_UP;
    case SCANCODE_KP_MINUS:  return BUTTON_PAGE_DOWN;
    case SCANCODE_BACKSPACE: return BUTTON_CANCEL;
    case SCANCODE_F5:        return BUTTON_TYPE_NAME;
    case SCANCODE_RETURN: case SCANCODE_ENTER: return BUTTON_OK;
    default:                 return RECT_NONE;
    }
}

/* the list redrawn from `first` with the pointer hidden */
static void selector_redraw(int16_t col, int16_t y, int16_t first, int16_t count, char *names)
{
    set_mouse_hidden(1);
    draw_file_list_page(col, y, first, count, names);
    set_mouse_hidden(0);
}

static const char blank_field[] = "        ";   /* the name field's eight cells, cleared before a name is drawn */

/* $1E55E: the file selector at cell column col8, row y: the names `pattern` matches (attribute `attr`) listed into
 * `names` and drawn four a page in dir.spr's window on the front screen (the back screen pointer borrowed until it
 * returns). Each round reads last_key and, with the left button down, the button under the mouse; F10 lists the files
 * again (the release also drops the pick and clears its field: STATUS.md, "Known bugs fixed", C); a row picks its name into the field, OK returns the picked name's slot, cancel returns 0. Page down: in the
 * pinned builds, as the original, while `first < count` (one empty page past the last), and an empty row clears the
 * pick; in the release only to a page with files, and an empty row keeps the pick (STATUS.md, "Known bugs fixed",
 * 21). In save mode (mode
 * 1) F5 types a name over `default_name` (dots when 0): the name with `extension` (strip_extension), or 0. Every read of
 * last_key / mouse_buttons goes through the kit's scheduled-write model; a case whose schedule runs out is void (0). */
char *file_selector(int16_t col8, int16_t y, char *names, int16_t mode, const char *extension, const char *default_name,
                    int16_t attr, const char *pattern)
{
    int16_t rects[SELECTOR_RECTS_BYTES / 2];
    int16_t count = list_save_files(attr, pattern, names);
    set_mouse_hidden(1);
    xbios_vsync();
    uint8_t *saved_back = screen_back;
    screen_back = screen_front;
    int16_t x = (int16_t)(col8 << CELL_SHIFT);
    draw_sprite(0, x, y, screen_back, dir_sprites);
    for (int n = 0; n < SELECTOR_RECTS; n++) {
        const int16_t *from = selector_rect_template[n];
        int16_t *to = rects + n * RECT_ENTRY_WORDS;
        to[RECT_ID_WORD] = from[RECT_ID_WORD];
        to[RECT_X_MIN_WORD] = (int16_t)(from[RECT_X_MIN_WORD] + x);
        to[RECT_X_MAX_WORD] = (int16_t)(from[RECT_X_MAX_WORD] + x);
        to[RECT_Y_MIN_WORD] = (int16_t)(from[RECT_Y_MIN_WORD] + y);
        to[RECT_Y_MAX_WORD] = (int16_t)(from[RECT_Y_MAX_WORD] + y);
    }
    rects[SELECTOR_RECTS * RECT_ENTRY_WORDS] = RECT_NONE;
    int16_t col = (int16_t)(col8 + SELECTOR_LIST_COLS);
    y = (int16_t)(y + SELECTOR_LIST_DY);
    int16_t field_y = (int16_t)(y + SELECTOR_FIELD_DY), first = 0, chosen = RECT_NONE;
    draw_file_list_page(col, y, first, count, names);
    set_mouse_hidden(0);
    for (;;) {
        uint16_t key_word;
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&last_key), SELECTOR_KEY_PC, &key_word))
            return 0;
        uint8_t key = (uint8_t)(key_word >> 8);  /* last_key is the word's high byte */
        int16_t button = selector_key_button(key);
        if (key == SCANCODE_F10) {
            count = list_save_files(attr, pattern, names);
            first = 0;
            selector_redraw(col, y, first, count, names);
#ifndef FMP_PINNED
            /* a fix (STATUS.md, "Known bugs fixed", C): the list read again, the pick goes with it -- the original kept
             * it, so OK after F10 returned whatever slot it named, past the new list's end too */
            chosen = RECT_NONE;
            set_mouse_hidden(1);
            draw_blank_field(col, field_y, FILE_LIST_INK, FILE_LIST_PAPER, blank_field);
            set_mouse_hidden(0);
#endif
        }
        int16_t pointer_x = mouse_x, pointer_y = mouse_y;
        if (sched_poll8(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), SELECTOR_CLICK_PC) == SELECTOR_CLICK)
            button = find_rect_at(pointer_x, pointer_y, rects);
        if (button >= 0 && button < FILE_LIST_ROWS) {
            if ((int16_t)(first + button) < count) {
                chosen = (int16_t)(button + first);
                set_mouse_hidden(1);
                draw_blank_field(col, field_y, FILE_LIST_INK, FILE_LIST_PAPER, blank_field);
                draw_text_cells(col, field_y, FILE_LIST_INK, FILE_LIST_PAPER, name_slot(names, chosen));
                set_mouse_hidden(0);
            } else {
#ifdef FMP_PINNED
                chosen = RECT_NONE;
#endif
                /* the release (STATUS.md, "Known bugs fixed", 21): an empty row keeps the pick -- the original cleared
                 * it while the field still showed its name, and OK then did nothing */
            }
        } else if (button == BUTTON_PAGE_UP) {
            if (first > 0) {
                first = (int16_t)(first - FILE_LIST_ROWS);
                selector_redraw(col, y, first, count, names);
            }
        } else if (button == BUTTON_PAGE_DOWN) {
#ifdef FMP_PINNED
            if (first < count) {
#else
            if (first + FILE_LIST_ROWS < count) {   /* the release's (see above) */
#endif
                first = (int16_t)(first + FILE_LIST_ROWS);
                selector_redraw(col, y, first, count, names);
            }
        } else if (button == BUTTON_CANCEL) {
            screen_back = saved_back;
            return 0;
        } else if (button == BUTTON_TYPE_NAME && mode == SELECTOR_SAVE_MODE) {
            set_mouse_hidden(1);
            draw_blank_field(col, field_y, TYPED_NAME_INK, TYPED_NAME_PAPER, default_name ? default_name : "........");
            if (!sched_wait8(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), 0, SELECTOR_TYPE_RELEASE_PC))
                return 0;
            set_text_colours(TYPED_NAME_INK, TYPED_NAME_PAPER);
            int16_t typed = input_text_field(selector_typed_name, col, field_y, SELECTOR_FIELD_LEN);
            screen_back = saved_back;
            return typed ? strip_extension(selector_typed_name, extension) : 0;
        } else if ((button == BUTTON_TYPE_NAME || button == BUTTON_OK) && chosen >= 0) {
            screen_back = saved_back;              /* type a name outside save mode: OK */
            return name_slot(names, chosen);
        }
        if (!sched_wait8(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), 0, SELECTOR_RELEASE_PC))
            return 0;
    }
}
