/* The file selector's helpers, verified against the original by test/test_catalog.py (gen_batch22.py). */
#include "machine.h"
#include "crt0.h"
#include "frame.h"
#include "gfx.h"
#include "text.h"
#include "misc.h"
#include "sched.h"
#include "tos.h"
#include "cursor.h"
#include "menu.h"
#include "board_view.h"


/* ---- choose_emblem_file ($1E28A) ---- */
/* the disk dialogs' opening (save_or_load_dialog, choose_emblem_file): the pointer hidden, the front screen kept on
 * the back one, a block Malloc'd for the selector's names; the block back */
uint32_t begin_file_dialog(uint8_t *image)
{
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + SCREEN_BACK_PTR));
    return (uint32_t)gemdos_malloc(image, SAVE_NAMES_BYTES);
}

#define EMBLEM_DIALOG_COL8  0x16                 /* file_selector's window: cell column, row */
#define EMBLEM_DIALOG_Y     0x18
#define EMBLEM_EXTENSION    FMP_ADDR(0x1e34cu)   /* "EMB" */
#define EMBLEM_PATTERN      FMP_ADDR(0x1e350u)   /* "*.EMB" */
#define EMBLEM_READ_ERROR_TEXT FMP_ADDR(0x1e356u) /* "READ ERROR" */
#define EMBLEM_LOAD_FAILED  (-1)

/* $1E28A: set-up's "load emblem": the file selector over *.EMB (not in save mode), the front screen kept on the back
 * one; the chosen file loaded into EMBLEM_FILE_BUFFER's block, READ ERROR shown when nothing was read. 0 (cancelled
 * too), or -1 on that failure. The names' block is Malloc'd for the selector and freed. */
int16_t choose_emblem_file(uint8_t *image)
{
    uint32_t names = begin_file_dialog(image);
    uint32_t chosen = file_selector(image, EMBLEM_DIALOG_COL8, EMBLEM_DIALOG_Y, names, 0, EMBLEM_EXTENSION, 0, 0,
                                    EMBLEM_PATTERN);
    int16_t result = 0;
    if (chosen && !load_file(image, chosen, be32(image + EMBLEM_FILE_BUFFER))) {
        show_message_wait(image, EMBLEM_READ_ERROR_TEXT);
        result = EMBLEM_LOAD_FAILED;
    }
    gemdos_mfree(image, names);
    copy_32000_bytes(image, be32(image + SCREEN_BACK_PTR), be32(image + SCREEN_FRONT_PTR));
    set_mouse_hidden(image, 0);
    xbios_vsync(image);
    return result;
}

/* $1E362: the name centred in the selector's title bar (gprintf "%s"); nothing for an empty name */
void draw_file_title(uint8_t *image, uint32_t name)
{
    FRAME_ARRAY(args, GPRINTF_LONG_ARG);
    int16_t length = (int16_t)crt_strlen((const char *)(image + name));
    if (!length)
        return;
    int16_t x = (int16_t)((int16_t)(TITLE_WIDTH - (int16_t)(length << CELL_SHIFT)) / 2 + TITLE_X0);
    fill_rect(image, TITLE_X0, TITLE_Y0, TITLE_X1, TITLE_Y1, TITLE_COLOUR);
    wr32(image + args, name);
    gprintf(image, x, TITLE_Y0, be32(image + SCREEN_BACK_PTR), TITLE_FORMAT, args);
}

/* $1EA5C: text opaque in ink on paper from column col (gprintf "%N%s") */
void draw_blank_field(uint8_t *image, int16_t col, int16_t y, int16_t ink, int16_t paper, uint32_t text)
{
    FRAME_ARRAY(args, GPRINTF_LONG_ARG);
    set_text_colours(image, ink, paper);
    wr32(image + args, text);
    gprintf(image, (int16_t)(col << CELL_SHIFT), y, be32(image + SCREEN_BACK_PTR), BLANK_FIELD_FORMAT, args);
}

/* $1E3D6: name up to its '.' (or NUL) into STRIPPED_NAME -- "sansnom" when that leaves nothing -- then '.' and
 * the extension; STRIPPED_NAME back */
uint32_t strip_extension(uint8_t *image, uint32_t name, uint32_t extension)
{
    uint32_t out = STRIPPED_NAME;
    image[STRIPPED_NAME] = 0;
    for (; image[name] != EXTENSION_DOT && image[name]; name++)
        image[out++] = image[name];
    if (!image[STRIPPED_NAME]) {
        crt_strcpy((char *)(image + STRIPPED_NAME), (const char *)(image + UNNAMED_FILE));
        out = STRIPPED_NAME + UNNAMED_FILE_LENGTH;
    }
    image[out++] = EXTENSION_DOT;
    crt_strcpy((char *)(image + out), (const char *)(image + extension));
    return STRIPPED_NAME;
}

/* $1E4E8: four rows from name `first`, each blanked with dots, then its name drawn while it is <= last */
void draw_file_list_page(uint8_t *image, int16_t col, int16_t y, int16_t first, int16_t last, uint32_t names)
{
    for (int16_t n = first; n < (int16_t)(first + FILE_LIST_ROWS); n++, y = (int16_t)(y + FILE_LIST_ROW_STEP)) {
        draw_blank_field(image, col, y, FILE_LIST_INK, FILE_LIST_PAPER, FILE_LIST_BLANK);
        if (n <= last)
            draw_text_cells(image, col, y, FILE_LIST_INK, FILE_LIST_PAPER, names + (uint32_t)(int32_t)(int16_t)(n * FILE_NAME_BYTES));
    }
}

/* input_text_field's three waits on LAST_KEY (the IKBD interrupt writes it), each at the instruction that re-reads
 * it: for a key, for Esc's release, for any other key's release */
#define KEY_DOWN_WAIT_PC    0x1eb22u
#define ESC_UP_WAIT_PC      0x1eb32u
#define KEY_UP_WAIT_PC      0x1ec1au

static int field_char(uint16_t ch)
{
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == ' ';
}

/* the cursor cell: the character at the end of a full field, else a dot after the text */
static void draw_field_cursor(uint8_t *image, int16_t col, int16_t y, int16_t last, uint16_t ch)
{
    set_text_colours(image, FIELD_CURSOR_INK, FIELD_CURSOR_PAPER);
    draw_char_at(image, (int16_t)((int16_t)(col + last) << CELL_SHIFT), y, be32(image + SCREEN_BACK_PTR), (int16_t)ch);
}

/* $1EAAE: up to max_len characters typed into a dot-filled field at (col, y): digits, letters and space go in
 * while there is room, Backspace takes the last back, Return ends it (the text cut at its first dot) and Esc
 * (once released) gives up with 0; after each other key, its release. 1 when the text is not empty. Each wait
 * polls LAST_KEY through the kit's scheduled-write model; a case whose schedule runs out is void (0). */
int16_t input_text_field(uint8_t *image, uint32_t buffer, int16_t col, int16_t y, int16_t max_len)
{
    crt_memset(image + buffer, (uint16_t)max_len, FIELD_DOT);
    image[buffer + max_len] = 0;
    draw_blank_field(image, col, y, FILE_LIST_INK, FILE_LIST_PAPER, buffer);
    draw_field_cursor(image, col, y, 0, FIELD_DOT);
    int16_t len = 0;
    for (;;) {
        uint16_t key;
        do
            if (!sched_poll16(image, LAST_KEY, KEY_DOWN_WAIT_PC, &key))
                return 0;
        while (!(key >> 8));                     /* LAST_KEY is the word's high byte */
        if (image[LAST_KEY] == SCANCODE_ESC) {
            sched_wait8(image, LAST_KEY, 0, ESC_UP_WAIT_PC);
            return 0;
        }
        uint16_t ch = image[KEY_ASCII + image[LAST_KEY]];
        int changed = 0;
        if (field_char(ch)) {
            if (len < max_len)
                image[buffer + len++] = (uint8_t)ch, changed = 1;
        } else if (ch == '\b' && len > 0) {
            image[buffer + --len] = FIELD_DOT, changed = 1;
        }
        if (changed) {
            draw_blank_field(image, col, y, FILE_LIST_INK, FILE_LIST_PAPER, buffer);
            int full = len == max_len;
            ch = full ? image[buffer + max_len - 1] : FIELD_DOT;   /* the Return test below reads this one */
            draw_field_cursor(image, col, y, full ? (int16_t)(max_len - 1) : len, ch);
        }
        if (ch == '\r')
            break;
        if (!sched_wait8(image, LAST_KEY, 0, KEY_UP_WAIT_PC))
            return 0;
    }
    for (int16_t n = 0; n < max_len; n++)
        if (image[buffer + n] == FIELD_DOT) {
            image[buffer + n] = 0;
            break;
        }
    return image[buffer] != 0;
}

/* $1E44A: the names `pattern` matches (Fsfirst / Fsnext, attribute `attr`) into SAVE_NAME_SLOT-byte slots at `names`,
 * the whole SAVE_NAMES_BYTES cleared first; each name copied from the DTA up to its NUL (not bounded by the slot).
 * The count. */
int16_t list_save_files(uint8_t *image, int16_t attr, uint32_t pattern, uint32_t names)
{
    uint32_t dta = (uint32_t)gemdos_fgetdta(image);
    int16_t status = (int16_t)gemdos_fsfirst(image, pattern, attr);
    for (int16_t n = 0; n < SAVE_NAMES_BYTES; n++)
        image[names + (uint32_t)n] = 0;
    int16_t count = 0;
    for (; !status; names += SAVE_NAME_SLOT) {
        count++;
        uint32_t to = names, from = dta + DTA_NAME;
        while (image[from])
            image[to++] = image[from++];
        image[to] = 0;
        status = (int16_t)gemdos_fsnext(image);
    }
    return count;
}

/* ---- file_selector ($1E55E) ---- */
#define SELECTOR_RECTS_TEMPLATE FMP_ADDR(0x29dccu) /* find_rect_at entries relative to the window's corner ... */
#define SELECTOR_RECTS      8                    /* ... eight of them, the table ended by a RECT_NONE id */
#define SELECTOR_RECTS_BYTES (SELECTOR_RECTS * RECT_ENTRY_BYTES + 2)
#define SELECTOR_LIST_COLS  2                    /* the list's cell column inside the window ... */
#define SELECTOR_LIST_DY    5                    /* ... and its row */
#define SELECTOR_FIELD_DY   0x27                 /* the name field, below the list */
#define SELECTOR_FIELD_LEN  8
#define SELECTOR_CLICK      2                    /* MOUSE_BUTTONS: the left button alone */
#define SELECTOR_TYPED_NAME FMP_ADDR(0x2a924u)   /* the name typed in save mode (input_text_field's buffer) */
#define SELECTOR_BLANK_NAME FMP_ADDR(0x1e9a0u)   /* "        ": the field cleared */
#define SELECTOR_DOTS_NAME  FMP_ADDR(0x1e9a9u)   /* "........": the field when no default name is given */
#define SELECTOR_SAVE_MODE  1                    /* file_selector's mode: 1 = saving, a name may be typed */
#define TYPED_NAME_INK      5
#define TYPED_NAME_PAPER    4
/* the buttons: the list's rows (find_rect_at ids 0-3, F1-F4), a page up / down (8 and keypad +, 9 and keypad -),
 * cancel (10, Backspace), type a name (11, F5), OK (12: Return or Enter, no rectangle); ids 4-7 do nothing */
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
static void selector_redraw(uint8_t *image, int16_t col, int16_t y, int16_t first, int16_t count, uint32_t names)
{
    set_mouse_hidden(image, 1);
    draw_file_list_page(image, col, y, first, count, names);
    set_mouse_hidden(image, 0);
}

/* the name slot `chosen` picks (the original's muls keeps the low word of the product, sign-extended) */
static uint32_t selector_name(uint32_t names, int16_t chosen)
{
    return names + (uint32_t)(int32_t)(int16_t)(chosen * SAVE_NAME_SLOT);
}

/* $1E55E: the file selector at cell column col8, row y: the names `pattern` matches (attribute `attr`) listed into
 * `names` and drawn four a page in dir.spr's window on the front screen (the back screen pointer borrowed until it
 * returns). Each round reads LAST_KEY and, with the left button down, the button under the mouse; F10 lists the files
 * again; a row picks its name into the field, OK returns the picked name's slot, cancel returns 0. In save mode
 * (mode 1) F5 types a name over `default_name` (dots when 0): the name with `extension` (strip_extension), or 0.
 * Every read of LAST_KEY / MOUSE_BUTTONS goes through the kit's scheduled-write model; a case whose schedule runs
 * out is void (0). */
uint32_t file_selector(uint8_t *image, int16_t col8, int16_t y, uint32_t names, int16_t mode, uint32_t extension,
                       uint32_t default_name, int16_t attr, uint32_t pattern)
{
    FRAME_ARRAY(rects, SELECTOR_RECTS_BYTES);
    int16_t count = list_save_files(image, attr, pattern, names);
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    uint32_t saved_back = be32(image + SCREEN_BACK_PTR);
    wr32(image + SCREEN_BACK_PTR, be32(image + SCREEN_FRONT_PTR));
    int16_t x = (int16_t)(col8 << CELL_SHIFT);
    draw_sprite(image, 0, x, y, be32(image + SCREEN_BACK_PTR), be32(image + DIR_SPRITES));
    for (uint32_t n = 0; n < SELECTOR_RECTS; n++) {
        uint32_t from = SELECTOR_RECTS_TEMPLATE + n * RECT_ENTRY_BYTES, to = rects + n * RECT_ENTRY_BYTES;
        wr16(image + to + RECT_ID, be16(image + from + RECT_ID));
        wr16(image + to + RECT_X_MIN, (uint16_t)(be16(image + from + RECT_X_MIN) + x));
        wr16(image + to + RECT_X_MAX, (uint16_t)(be16(image + from + RECT_X_MAX) + x));
        wr16(image + to + RECT_Y_MIN, (uint16_t)(be16(image + from + RECT_Y_MIN) + y));
        wr16(image + to + RECT_Y_MAX, (uint16_t)(be16(image + from + RECT_Y_MAX) + y));
    }
    wr16(image + rects + SELECTOR_RECTS * RECT_ENTRY_BYTES, (uint16_t)RECT_NONE);
    int16_t col = (int16_t)(col8 + SELECTOR_LIST_COLS);
    y = (int16_t)(y + SELECTOR_LIST_DY);
    int16_t field_y = (int16_t)(y + SELECTOR_FIELD_DY), first = 0, chosen = RECT_NONE;
    draw_file_list_page(image, col, y, first, count, names);
    set_mouse_hidden(image, 0);
    for (;;) {
        uint16_t key_word;
        if (!sched_poll16(image, LAST_KEY, SELECTOR_KEY_PC, &key_word))
            return 0;
        uint8_t key = (uint8_t)(key_word >> 8);  /* LAST_KEY is the word's high byte */
        int16_t button = selector_key_button(key);
        if (key == SCANCODE_F10) {
            count = list_save_files(image, attr, pattern, names);
            first = 0;
            selector_redraw(image, col, y, first, count, names);
        }
        int16_t mouse_x = (int16_t)be16(image + MOUSE_X), mouse_y = (int16_t)be16(image + MOUSE_Y);
        if (sched_poll8(image, MOUSE_BUTTONS, SELECTOR_CLICK_PC) == SELECTOR_CLICK)
            button = find_rect_at(image, mouse_x, mouse_y, rects);
        if (button >= 0 && button < FILE_LIST_ROWS) {
            if ((int16_t)(first + button) < count) {
                chosen = (int16_t)(button + first);
                set_mouse_hidden(image, 1);
                draw_blank_field(image, col, field_y, FILE_LIST_INK, FILE_LIST_PAPER, SELECTOR_BLANK_NAME);
                draw_text_cells(image, col, field_y, FILE_LIST_INK, FILE_LIST_PAPER, selector_name(names, chosen));
                set_mouse_hidden(image, 0);
            } else {
                chosen = RECT_NONE;
            }
        } else if (button == BUTTON_PAGE_UP) {
            if (first > 0) {
                first = (int16_t)(first - FILE_LIST_ROWS);
                selector_redraw(image, col, y, first, count, names);
            }
        } else if (button == BUTTON_PAGE_DOWN) {
            if (first < count) {
                first = (int16_t)(first + FILE_LIST_ROWS);
                selector_redraw(image, col, y, first, count, names);
            }
        } else if (button == BUTTON_CANCEL) {
            wr32(image + SCREEN_BACK_PTR, saved_back);
            return 0;
        } else if (button == BUTTON_TYPE_NAME && mode == SELECTOR_SAVE_MODE) {
            set_mouse_hidden(image, 1);
            draw_blank_field(image, col, field_y, TYPED_NAME_INK, TYPED_NAME_PAPER, default_name ? default_name : SELECTOR_DOTS_NAME);
            if (!sched_wait8(image, MOUSE_BUTTONS, 0, SELECTOR_TYPE_RELEASE_PC))
                return 0;
            set_text_colours(image, TYPED_NAME_INK, TYPED_NAME_PAPER);
            int16_t typed = input_text_field(image, SELECTOR_TYPED_NAME, col, field_y, SELECTOR_FIELD_LEN);
            wr32(image + SCREEN_BACK_PTR, saved_back);
            return typed ? strip_extension(image, SELECTOR_TYPED_NAME, extension) : 0;
        } else if ((button == BUTTON_TYPE_NAME || button == BUTTON_OK) && chosen >= 0) {
            wr32(image + SCREEN_BACK_PTR, saved_back);    /* type a name outside save mode: OK */
            return selector_name(names, chosen);
        }
        if (!sched_wait8(image, MOUSE_BUTTONS, 0, SELECTOR_RELEASE_PC))
            return 0;
    }
}
