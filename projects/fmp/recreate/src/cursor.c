/* cursor module: the mouse cursor, verified against the original on the target (make test; gen_batch9.py and the
 * cursor's batches). Native (batch 136): the cursor's state, its shapes and the key-mouse step tables are defined here,
 * pinned (include/fmp_at.h), initializers FULL.PRG's; what the VBL routines share with the main program is volatile. */
#include "machine.h"
#include "fmp_at.h"
#include "cursor.h"
#include "playfield.h"
#include "gfx.h"
#include "ikbd.h"
#include "screen.h"
#include "tos.h"
#include "ste.h"

FMP_AT(0x2a1a8) volatile uint8_t mouse_clamped = MOUSE_CLAMP_ON;
FMP_AT(0x2a1aa) uint16_t key_mouse_speed = 2;
FMP_AT(0x2a254) int16_t mouse_box[MOUSE_BOX_WORDS] = {0, 0, 319, 199};
FMP_AT(0x2a264) uint32_t *mouse_vbl_slot;
FMP_AT(0x2a268) int16_t cursor_height = CURSOR_ROWS;
FMP_AT(0x2a26a) int16_t cursor_drawn_x;
FMP_AT(0x2a26c) int16_t cursor_drawn_y;
FMP_AT(0x2a26e) int16_t cursor_x;
FMP_AT(0x2a270) int16_t cursor_y;
FMP_AT(0x2a272) uint8_t *cursor_drawn_screen;
FMP_AT(0x2a276) volatile uint8_t cursor_visible;
FMP_AT(0x2a278) uint8_t *cursor_screen_addr;
FMP_AT(0x2a27c) uint8_t cursor_background[CURSOR_ROWS][CURSOR_ROW_BYTES] __attribute__((aligned(2)));   /* copied by longs */
/* the cursor shapes, in their order in memory (shape_slots below picks them, not in this order) */
FMP_AT(0x2a3c4) const uint16_t cursor_shape_data[CURSOR_SHAPE_COUNT][CURSOR_SHAPE_WORDS] = {
    {0x0000, 0x6000, 0x7000, 0x7800, 0x7c00, 0x7e00, 0x7f00, 0x7f80,
     0x7fc0, 0x7e00, 0x6600, 0x0600, 0x0300, 0x0300, 0x0000, 0x0000,
     0xe000, 0xf000, 0xf800, 0xfc00, 0xfe00, 0xff00, 0xff80, 0xffc0,
     0xffe0, 0xffe0, 0xff00, 0xef00, 0x0780, 0x0780, 0x0780, 0x0000},
    {0x0000, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x7c7c, 0x0100,
     0x0100, 0x0100, 0x0100, 0x0100, 0x0000, 0x0000, 0x0000, 0x0000,
     0x0100, 0x0380, 0x0380, 0x0380, 0x0380, 0x7ffc, 0xfc7e, 0x7ffc,
     0x0380, 0x0380, 0x0380, 0x0380, 0x0100, 0x0000, 0x0000, 0x0000},
    {0x0000, 0x0000, 0x0300, 0x0300, 0x0780, 0x0780, 0x0fc0, 0x0fc0,
     0x1fe0, 0x1fe0, 0x0300, 0x0300, 0x0300, 0x0000, 0x0000, 0x0000,
     0x0000, 0x0300, 0x0780, 0x0780, 0x0fc0, 0x0fc0, 0x1fe0, 0x1fe0,
     0x3ff0, 0x3ff0, 0x3ff0, 0x0780, 0x0780, 0x0780, 0x0000, 0x0000},
    {0x0000, 0x0000, 0x0300, 0x0300, 0x0300, 0x1fe0, 0x1fe0, 0x0fc0,
     0x0fc0, 0x0780, 0x0780, 0x0300, 0x0300, 0x0000, 0x0000, 0x0000,
     0x0000, 0x0780, 0x0780, 0x0780, 0x3ff0, 0x3ff0, 0x3ff0, 0x1fe0,
     0x1fe0, 0x0fc0, 0x0fc0, 0x0780, 0x0780, 0x0300, 0x0000, 0x0000},
    {0x0000, 0x0000, 0x0000, 0x0000, 0x0700, 0x07c0, 0x07f0, 0x7ffc,
     0x7ffc, 0x07f0, 0x07c0, 0x0700, 0x0000, 0x0000, 0x0000, 0x0000,
     0x0000, 0x0000, 0x0000, 0x0e00, 0x0f80, 0x0fe0, 0xfff8, 0xfffe,
     0xfffe, 0xfff8, 0x0fe0, 0x0f80, 0x0e00, 0x0000, 0x0000, 0x0000},
    {0x0000, 0x0000, 0x0000, 0x0000, 0x00e0, 0x03e0, 0x0fe0, 0x3ffe,
     0x3ffe, 0x0fe0, 0x03e0, 0x00e0, 0x0000, 0x0000, 0x0000, 0x0000,
     0x0000, 0x0000, 0x0000, 0x0070, 0x01f0, 0x07f0, 0x1fff, 0x7fff,
     0x7fff, 0x1fff, 0x07f0, 0x01f0, 0x0070, 0x0000, 0x0000, 0x0000},
    {0x0380, 0x0c60, 0x1010, 0x2808, 0x2808, 0x5004, 0x5004, 0x5004,
     0x2808, 0x2008, 0x1018, 0x0c78, 0x019c, 0x000e, 0x0007, 0x0000,
     0x03e0, 0x0c70, 0x1018, 0x280c, 0x280c, 0x5006, 0x5006, 0x5006,
     0x280c, 0x200c, 0x1018, 0x0c78, 0x01fc, 0x001e, 0x000f, 0x0007},
    {0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
     0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
     0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
     0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000},
    {0x7ffe, 0xa005, 0xa005, 0xa005, 0xa005, 0xa005, 0xa005, 0x9ff9,
     0x8001, 0x8001, 0x8ff1, 0x9609, 0x9609, 0x5609, 0x3ffe, 0x0000,
     0x7ffe, 0xfffd, 0xfffd, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
     0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0x7fff, 0x3ffe, 0x0000},
};
FMP_AT(0x2a37c) const uint16_t *const cursor_shapes[CURSOR_SHAPE_COUNT] = {
    cursor_shape_data[0], cursor_shape_data[1], cursor_shape_data[2], cursor_shape_data[4], cursor_shape_data[3],
    cursor_shape_data[5], cursor_shape_data[6], cursor_shape_data[8], cursor_shape_data[7],
};
FMP_AT(0x2a3a0) const uint16_t *cursor_shape = cursor_shape_data[0];
/* per action mode, its custom cursor (the deployment's is mode 2's, MODE_MOVE): 16 data words, then 16 mask words. The
 * original's table has nine pointers; modes 6-8's point at the shapes of other sizes below. */
FMP_AT(0x2988e) const uint16_t mode_cursor_shape_data[MODE_CURSOR_DATA_SHAPES][CURSOR_SHAPE_WORDS] = {
    {0x0000, 0x783c, 0x783c, 0x701c, 0x783c, 0x0440, 0x0280, 0x0000,
     0x0280, 0x0440, 0x783c, 0x701c, 0x783c, 0x783c, 0x0000, 0x0000,
     0xfc7e, 0xfc7e, 0xf83e, 0xf83e, 0xfc7e, 0xcee6, 0x06c0, 0x0000,
     0x06c0, 0xcee6, 0xfc7e, 0xf83e, 0xf83e, 0xfc7e, 0xfc7e, 0x0000},
    {0x1c38, 0x1c38, 0x1c38, 0x1c38, 0x1c38, 0x3e7c, 0x3e7c, 0x3ffc,
     0x3ffc, 0x3ffc, 0x3e7c, 0x3e7c, 0x7ffe, 0x7ffe, 0x0000, 0x0000,
     0x0810, 0x0810, 0x0810, 0x0810, 0x0810, 0x0810, 0x1c38, 0x1db8,
     0x1db8, 0x1c38, 0x1c38, 0x1c38, 0x3e7c, 0x0000, 0x0000, 0x0000},
    {0x0000, 0x0380, 0x0380, 0x0380, 0x0100, 0x0100, 0x1ff0, 0x3ff8,
     0x3ef8, 0x7c7c, 0x783c, 0x701c, 0x701c, 0x3018, 0x1010, 0x0c60,
     0x07c0, 0x07c0, 0x07c0, 0x07c0, 0x0380, 0x1ff0, 0x3ff8, 0x7ffc,
     0x7efc, 0xfc7e, 0xf83e, 0xf01e, 0xf01e, 0x701c, 0x3018, 0x1c70},
    {0x0000, 0x0000, 0x0000, 0x0004, 0x0008, 0x0010, 0x01e0, 0x03c0,
     0x0780, 0x0800, 0x1000, 0x2000, 0x0000, 0x0000, 0x0000, 0x0000,
     0x0000, 0x0000, 0x0006, 0x000e, 0x009c, 0x01b8, 0x03f0, 0x07e0,
     0x0fc0, 0x1d80, 0x3900, 0x7000, 0x6000, 0x0000, 0x0000, 0x0000},
    {0x0000, 0x07ef, 0x0fff, 0x1fef, 0x3fff, 0x7fef, 0xffe0, 0xe0e0,
     0xe0e0, 0xe0e0, 0xe4e0, 0xeee0, 0x7ee0, 0x3ee0, 0x14e0, 0x0000,
     0x0000, 0x0000, 0x07c6, 0x0fc6, 0x1fc6, 0x3fc0, 0x60c0, 0x4040,
     0x4040, 0x4040, 0x4040, 0x4440, 0x3e40, 0x1440, 0x0000, 0x0000},
    {0x0000, 0x0030, 0x0070, 0x0060, 0x0066, 0x00fe, 0x01fc, 0x03e0,
     0x07c0, 0x0f80, 0x7f00, 0xfe00, 0xcc00, 0x0c00, 0x1c00, 0x1800,
     0x0000, 0x0000, 0x0030, 0x0020, 0x0024, 0x007c, 0x00e0, 0x01c0,
     0x0380, 0x0700, 0x0e00, 0x7c00, 0x4800, 0x0800, 0x1800, 0x0000},
};
/* modes 6-8's shapes, of other sizes: 6 and 7 the words up to the next shape, 8 a plain 32-word shape */
FMP_AT(0x29a0e) const uint16_t mode_cursor_shape_6[MODE_CURSOR_6_WORDS] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0ff0, 0x0ff0, 0x0ff0, 0x0ff0,
    0x0ff0, 0x0ff0, 0x0ff0, 0x0ff0, 0x0ff0, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x07e0, 0x07e0,
    0x07e0, 0x07e0, 0x07e0, 0x07e0, 0x07e0, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000,
};
FMP_AT(0x29a52) const uint16_t mode_cursor_shape_7[MODE_CURSOR_7_WORDS] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x01f0, 0x01f8, 0x1ffc,
    0x1ffe, 0x1ffc, 0x01f8, 0x01f0, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x01f0,
    0x01f8, 0x1ffc, 0x1ffe, 0x1ffc, 0x01f8, 0x01f0, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000,
};
FMP_AT(0x29a9a) const uint16_t mode_cursor_shape_8[CURSOR_SHAPE_WORDS] = {
    0x0100, 0x0380, 0x07c0, 0x0fe0, 0x1ff0, 0x3ff8, 0x7ffc, 0x7ffc,
    0x0380, 0x0380, 0x0380, 0x07c0, 0x0ee0, 0x0ee0, 0x0000, 0x0000,
    0x0000, 0x0100, 0x0380, 0x07c0, 0x0fe0, 0x1ff0, 0x3ff8, 0x0100,
    0x0100, 0x0100, 0x0100, 0x0280, 0x0440, 0x0000, 0x0000, 0x0000,
};
FMP_AT(0x2986a) const uint16_t *const mode_cursor_shapes[MODE_CURSOR_COUNT] = {
    mode_cursor_shape_data[0], mode_cursor_shape_data[1], mode_cursor_shape_data[2], mode_cursor_shape_data[3],
    mode_cursor_shape_data[4], mode_cursor_shape_data[5], mode_cursor_shape_6, mode_cursor_shape_7, mode_cursor_shape_8,
};
/* past CURSOR_RIGHT_X, by pixel: the planes' word keeping the cursor's pixels left of the screen's edge */
FMP_AT(0x2a3a4) const uint16_t cursor_edge_masks[CURSOR_EDGE_PIXELS] = {
    0xffff, 0xfffe, 0xfffc, 0xfff8, 0xfff0, 0xffe0, 0xffc0, 0xff80,
    0xff00, 0xfe00, 0xfc00, 0xf800, 0xf000, 0xe000, 0xc000, 0x8000,
};
/* ikbd_vbl's step per KEY_MOUSE_DIRECTION (16 directions and a pad word each), in TEXT */
FMP_AT(0x26770) const int16_t key_mouse_dx[KEY_MOUSE_STEPS] = {0, 0, 0, 0, -1, -1, -1, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0};
FMP_AT(0x26792) const int16_t key_mouse_dy[KEY_MOUSE_STEPS] = {0, -1, 1, 0, 0, -1, 1, 0, 0, -1, 1, 0, 0, 0, 0, 0, 0};

/* THE SCREEN THE CURSOR IS DRAWN ON. The front screen, 160 bytes a row; in the release build on an STE, while the
 * board glides (include/playfield.h), the window's place in the picture shown: its row stride, and the pixel shift
 * its x is drawn further right by. The stride a background was saved with is kept for putting it back. */
#if !defined(FMP_PINNED) && defined(FMP_STE)
#define CURSOR_SCREEN       playfield_cursor_screen(screen_front)
#define CURSOR_STRIDE       playfield_cursor_stride()
#define CURSOR_DX           playfield_cursor_dx()
static uint16_t saved_stride = SCREEN_ROW_BYTES;
#define SAVED_STRIDE        saved_stride
#else
#define CURSOR_SCREEN       screen_front
#define CURSOR_STRIDE       SCREEN_ROW_BYTES
#define CURSOR_DX           0
#define SAVED_STRIDE        SCREEN_ROW_BYTES
#endif

/* the screen byte of the cursor's top-left group: x's group (a byte offset, as a word: `adda.w`) on row y (the
 * release build's playfield rows passing 32 KB: the whole product) */
static uint8_t *cursor_at(uint8_t *screen)
{
    screen += (int16_t)(uint16_t)(((uint16_t)(cursor_x + CURSOR_DX) & ~(PIXEL_GROUP - 1)) >> 1);
#if !defined(FMP_PINNED) && defined(FMP_STE)
    return screen + (int32_t)cursor_y * CURSOR_STRIDE;
#else
    return screen + (int16_t)(uint16_t)(cursor_y * SCREEN_ROW_BYTES);
#endif
}

/* height + 1 rows of CURSOR_ROW_BYTES from `from` to `to`, the screen side stepping a whole row: a long at a time, as
 * the original's four move.l a row (a byte at a time took the VBL routine 16,000 cycles a copy, long enough for the
 * beam to show the pointer gone) */
static void copy_cursor_rows(const uint8_t *from, uint32_t from_step, uint8_t *to, uint32_t to_step, int16_t height)
{
    for (int16_t row = 0; row <= height; row++, from += from_step, to += to_step)
        for (uint32_t at = 0; at < CURSOR_ROW_BYTES; at += sizeof(uint32_t))
            wr32(to + at, be32(from + at));
}

/* $26B16 (asm): the block under the cursor on the front screen saved to cursor_background, and where it was taken from
 * to cursor_screen_addr; nothing without a cursor (negative height). The offsets are added as words (`adda.w`). */
void save_cursor_background(void)
{
    int16_t height = cursor_height;
    if (height < 0)
        return;
    uint8_t *at = cursor_at(CURSOR_SCREEN);
    cursor_screen_addr = at;
#if !defined(FMP_PINNED) && defined(FMP_STE)
    saved_stride = CURSOR_STRIDE;
#endif
    copy_cursor_rows(at, SAVED_STRIDE, cursor_background[0], CURSOR_ROW_BYTES, height);
}

/* $26B5E (asm): cursor_background put back where it was saved from */
void restore_cursor_background(void)
{
    int16_t height = cursor_height;
    if (height < 0)
        return;
    copy_cursor_rows(cursor_background[0], CURSOR_ROW_BYTES, cursor_screen_addr, SAVED_STRIDE, height);
}

/* $26C3C (asm): 0 shows the cursor (once: the drawn position and screen are forgotten so the next VBL draws it
 * afresh); else it is hidden, and its background put back when it was drawn on the front screen */
void set_mouse_hidden(int16_t hide)
{
    if (!hide) {
        if (cursor_visible)
            return;
        cursor_drawn_x = 0;
        cursor_drawn_y = 0;
        cursor_drawn_screen = 0;
        __asm__ volatile("" ::: "memory");       /* the stores above first, as the original orders them: the VBL reads them */
        cursor_visible = CURSOR_SHOWN;
        return;
    }
    if (!cursor_visible)
        return;
    cursor_visible = 0;
    if (CURSOR_SCREEN == cursor_drawn_screen)
        restore_cursor_background();
}

/* $26ADC: the cursor's shape: kept (-1), the caller's (0), or shape n of cursor_shapes (n * 4 a word, so a negative n
 * reads below the table, and n past 9 the pinned words after it -- defined only in the pinned layout); the previous
 * shape back */
const uint16_t *set_mouse_cursor_shape(int16_t shape, const uint16_t *custom)
{
    const uint16_t *previous = cursor_shape;
    if (shape == CURSOR_SHAPE_CUSTOM)
        cursor_shape = custom;
    else if (shape != CURSOR_SHAPE_KEEP)
        cursor_shape = *(const uint16_t *const *)((const uint8_t *)cursor_shapes + (int16_t)(shape * 4) - 4);
    return previous;
}

/* one axis: below its min it becomes the min, and -- tested on the value as it was -- above its max the max */
static void clamp_axis(volatile int16_t *value, int16_t min, int16_t max)
{
    int16_t was = *value;
    if (was < min)
        *value = min;
    if (was > max)
        *value = max;
}

/* $267DE (asm): when mouse_clamped, the pointer pulled back into its box */
void clamp_mouse_position(void)
{
    if (!mouse_clamped)
        return;
    clamp_axis(&mouse_x, mouse_box[MOUSE_BOX_MIN_X], mouse_box[MOUSE_BOX_MAX_X]);
    clamp_axis(&mouse_y, mouse_box[MOUSE_BOX_MIN_Y], mouse_box[MOUSE_BOX_MAX_Y]);
}

/* $26C18 (supervisor): mouse_cursor_vbl in the first free slot of the VBL queue (_vblqueue's first seven; the
 * seventh when none is free, as the original's dbeq leaves it), and the slot noted in mouse_vbl_slot */
void install_mouse_vbl_sv(void)
{
    uint32_t *base = (uint32_t *)(uintptr_t)be32(LOW_MEMORY + VBLQUEUE), *slot = base;
    for (int n = 0; n < VBL_SLOTS_SEARCHED; n++, slot++)
        if (!*slot)
            break;
    if (slot == base + VBL_SLOTS_SEARCHED)
        slot--;                                  /* none free: the last one tested */
    *slot = MOUSE_CURSOR_VBL;
    mouse_vbl_slot = slot;
}

/* $26C32 (supervisor): the slot install_mouse_vbl_sv took cleared */
void remove_mouse_vbl_sv(void)
{
    *mouse_vbl_slot = 0;
}

/* $26B86 (glue: d5 the plane mask): the cursor shape's cursor_height + 1 rows (a data word then, 16 words on, its
 * mask word, each ANDed with the plane mask's low word) shifted by cursor_x & 15 across two 16-pixel groups at
 * cursor_screen_addr, the same bits in all four planes: the mask's pixels cleared, the data's set */
void draw_cursor_sprite(uint32_t plane_mask)
{
    int16_t rows = cursor_height;
    if (rows < 0)
        return;
    const uint16_t *shape = cursor_shape;
    uint8_t *at = cursor_screen_addr;
    unsigned shift = (uint16_t)(cursor_x + CURSOR_DX) & (PIXEL_GROUP - 1);
    uint16_t mask = (uint16_t)plane_mask;
    for (int16_t row = rows; row >= 0; row--, shape++, at += SAVED_STRIDE) {
        uint32_t data = ((uint32_t)(shape[0] & mask) << 16) >> shift;
        uint32_t keep = ~(((uint32_t)(shape[CURSOR_MASK_OFFSET / 2] & mask) << 16) >> shift);
        /* the shifted row's two groups, word by word (a long built and split per plane took the VBL 9,000 cycles) */
        uint16_t data_left = (uint16_t)(data >> 16), data_right = (uint16_t)data;
        uint16_t keep_left = (uint16_t)(keep >> 16), keep_right = (uint16_t)keep;
        for (int plane = 0; plane < PLANES; plane++) {
            uint8_t *left = at + plane * 2, *right = left + PLANES * 2;
            wr16(right, (uint16_t)((be16(right) & keep_right) | data_right));
            wr16(left, (uint16_t)((be16(left) & keep_left) | data_left));
        }
    }
}

/* mouse_cursor_vbl's cursor: while shown, at the mouse -- unless neither it nor the front screen moved -- the old
 * background put back (only on the same screen), the right edge's plane mask and the bottom's row count worked out,
 * the new background saved and the cursor drawn; where and on which screen noted */
static void cursor_vbl(void)
{
    if (!cursor_visible)
        return;
    int16_t x = mouse_x, y = mouse_y;
    cursor_x = x;
    cursor_y = y;
    if (CURSOR_SCREEN == cursor_drawn_screen) {
        if (x == cursor_drawn_x && y == cursor_drawn_y)
            return;
        restore_cursor_background();
    }
    uint32_t plane_mask = CURSOR_ALL_PLANES;
    int16_t past_right = (int16_t)(cursor_x - CURSOR_RIGHT_X);
    if (past_right > 0)
        plane_mask = *(const uint16_t *)((const uint8_t *)cursor_edge_masks + (int16_t)(past_right * 2));
    cursor_height = CURSOR_ROWS - 1;
    int16_t past_bottom = (int16_t)(cursor_y - CURSOR_BOTTOM_Y);
    if (past_bottom > 0)
        cursor_height = (int16_t)(CURSOR_ROWS - 1 - past_bottom);
    save_cursor_background();
    draw_cursor_sprite(plane_mask);
    cursor_drawn_x = cursor_x;
    cursor_drawn_y = cursor_y;
    cursor_drawn_screen = CURSOR_SCREEN;
}

/* $26C88 (a VBL routine): the cursor (cursor_vbl); in the release build the STE's glide first and its extras */
void mouse_cursor_vbl(void)
{
#if !defined(FMP_PINNED) && defined(FMP_STE)
    playfield_vbl();                             /* the release build's STE glide first: the video set before the frame
                                                  * shows (include/playfield.h) */
#endif
#ifdef FMP_STE
    ste_vbl();                                   /* the release build's key flash and DMA sound (include/ste.h) */
#endif
    cursor_vbl();
}

/* `value` added to the word in one `add.w` to memory, as the original adds: an interrupt cannot fall between the read
 * and the write (the ACIA's, level 6, adds a mouse packet to the same words; a load and a store apart could lose it) */
static void add_word_uninterrupted(volatile int16_t *word, int16_t value)
{
    __asm__ volatile("add.w %1,%0" : "+m"(*word) : "d"(value) : "cc");
}

/* the low word of `value` shifted left by `count` as lsl.w does it: the count taken mod 64, 16 or more clearing it */
static uint16_t lsl_word(int16_t value, uint16_t count)
{
    count &= LSL_COUNT_MASK;
    return count >= WORD_BITS ? 0 : (uint16_t)((uint16_t)value << count);
}

/* $267B4 (a VBL routine): the joystick / arrow keys' direction (key_mouse_direction's low four bits) moves the mouse
 * a step of the direction tables, shifted left by key_mouse_speed; then clamp_mouse_position, which it runs into */
void ikbd_vbl(void)
{
    uint16_t speed = key_mouse_speed;
    unsigned step = key_mouse_direction & KEY_MOUSE_DIRECTIONS;
    add_word_uninterrupted(&mouse_x, (int16_t)lsl_word(key_mouse_dx[step], speed));
    add_word_uninterrupted(&mouse_y, (int16_t)lsl_word(key_mouse_dy[step], speed));
    clamp_mouse_position();
}

/* $26D2E: the mouse centred and mouse_cursor_vbl hooked into the VBL queue (install_mouse_vbl_sv, by Supexec) */
void init_mouse_cursor(void)
{
    mouse_x = MOUSE_START_X;
    mouse_y = MOUSE_START_Y;
    SUPEXEC(INSTALL_MOUSE_VBL_SV, install_mouse_vbl_sv);
}

/* $26D52: ...and unhooked (remove_mouse_vbl_sv, by Supexec) */
void remove_mouse_cursor(void)
{
    SUPEXEC(REMOVE_MOUSE_VBL_SV, remove_mouse_vbl_sv);
}
