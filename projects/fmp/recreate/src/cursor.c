/* cursor module helpers, verified against the original by test/test_catalog.py (gen_batch9.py). */
#include "machine.h"
#include "cursor.h"
#include "gfx.h"
#include "board_view.h"
#include "tos.h"

/* height + 1 rows of CURSOR_ROW_BYTES from `from` to `to`, the screen side stepping a whole row */
static void copy_cursor_rows(uint8_t *image, uint32_t from, uint32_t from_step, uint32_t to, uint32_t to_step, int16_t height)
{
    for (int16_t row = 0; row <= height; row++, from += from_step, to += to_step)
        for (uint32_t at = 0; at < CURSOR_ROW_BYTES; at++)
            image[to + at] = image[from + at];
}

/* $26B16 (asm): the block under the cursor on the front screen saved to CURSOR_BACKGROUND, and where it was
 * taken from to CURSOR_SCREEN_ADDR; nothing without a cursor (negative height). The offsets are added as words
 * (`adda.w`). */
void save_cursor_background(uint8_t *image)
{
    int16_t height = (int16_t)be16(image + CURSOR_HEIGHT);
    if (height < 0)
        return;
    uint32_t at = be32(image + SCREEN_FRONT_PTR);
    at += (uint32_t)(int32_t)(int16_t)(uint16_t)((be16(image + CURSOR_X) & ~(PIXEL_GROUP - 1)) >> 1);
    at += (uint32_t)(int32_t)(int16_t)(uint16_t)(be16(image + CURSOR_Y) * SCREEN_ROW_BYTES);
    wr32(image + CURSOR_SCREEN_ADDR, at);
    copy_cursor_rows(image, at, SCREEN_ROW_BYTES, CURSOR_BACKGROUND, CURSOR_ROW_BYTES, height);
}

/* $26B5E (asm): CURSOR_BACKGROUND put back where it was saved from */
void restore_cursor_background(uint8_t *image)
{
    int16_t height = (int16_t)be16(image + CURSOR_HEIGHT);
    if (height < 0)
        return;
    copy_cursor_rows(image, CURSOR_BACKGROUND, CURSOR_ROW_BYTES, be32(image + CURSOR_SCREEN_ADDR), SCREEN_ROW_BYTES, height);
}

/* $26C3C (asm): 0 shows the cursor (once: the drawn position and screen are forgotten so the next VBL draws it
 * afresh); else it is hidden, and its background put back when it was drawn on the front screen */
void set_mouse_hidden(uint8_t *image, int16_t hide)
{
    if (!hide) {
        if (image[CURSOR_VISIBLE])
            return;
        wr16(image + CURSOR_DRAWN_X, 0);
        wr16(image + CURSOR_DRAWN_Y, 0);
        wr32(image + CURSOR_DRAWN_SCREEN, 0);
        image[CURSOR_VISIBLE] = CURSOR_SHOWN;
        return;
    }
    if (!image[CURSOR_VISIBLE])
        return;
    image[CURSOR_VISIBLE] = 0;
    if (be32(image + SCREEN_FRONT_PTR) == be32(image + CURSOR_DRAWN_SCREEN))
        restore_cursor_background(image);
}

/* $26ADC: the cursor's shape: kept (-1), the caller's (0), or shape n of CURSOR_SHAPES (n * 4 a word, so a
 * negative n reads below the table); the previous shape back */
uint32_t set_mouse_cursor_shape(uint8_t *image, int16_t shape, uint32_t custom)
{
    uint32_t previous = be32(image + CURSOR_SHAPE);
    if (shape == CURSOR_SHAPE_CUSTOM)
        wr32(image + CURSOR_SHAPE, custom);
    else if (shape != CURSOR_SHAPE_KEEP)
        wr32(image + CURSOR_SHAPE, be32(image + (CURSOR_SHAPES + (uint32_t)(int32_t)(int16_t)(shape * 4) - 4)));
    return previous;
}

/* one axis: below its min it becomes the min, and -- tested on the value as it was -- above its max the max */
static void clamp_axis(uint8_t *image, uint32_t value, uint32_t min, uint32_t max)
{
    int16_t was = (int16_t)be16(image + value);
    if (was < (int16_t)be16(image + min))
        wr16(image + value, be16(image + min));
    if (was > (int16_t)be16(image + max))
        wr16(image + value, be16(image + max));
}

/* $267DE (asm): when MOUSE_CLAMPED, the pointer pulled back into its box */
void clamp_mouse_position(uint8_t *image)
{
    if (!image[MOUSE_CLAMPED])
        return;
    clamp_axis(image, MOUSE_X, MOUSE_MIN_X, MOUSE_MAX_X);
    clamp_axis(image, MOUSE_Y, MOUSE_MIN_Y, MOUSE_MAX_Y);
}

/* $26C18 (supervisor): mouse_cursor_vbl in the first free slot of the VBL queue (_vblqueue's first seven; the
 * seventh when none is free, as the original's dbeq leaves it), and the slot noted in MOUSE_VBL_SLOT */
void install_mouse_vbl_sv(uint8_t *image)
{
    uint32_t base = be32(image + VBLQUEUE), slot = base;
    for (int n = 0; n < VBL_SLOTS_SEARCHED; n++, slot += VBL_SLOT_BYTES)
        if (!be32(image + slot))
            break;
    if (slot == base + VBL_SLOT_BYTES * VBL_SLOTS_SEARCHED)
        slot -= VBL_SLOT_BYTES;                  /* none free: the last one tested */
    wr32(image + slot, MOUSE_CURSOR_VBL);
    wr32(image + MOUSE_VBL_SLOT, slot);
}

/* $26C32 (supervisor): the slot install_mouse_vbl_sv took cleared */
void remove_mouse_vbl_sv(uint8_t *image)
{
    wr32(image + be32(image + MOUSE_VBL_SLOT), 0);
}

/* $26B86 (glue: d5 the plane mask): the cursor shape's CURSOR_HEIGHT + 1 rows (a data word then, 16 words on,
 * its mask word, each ANDed with the plane mask's low word) shifted by CURSOR_X & 15 across two 16-pixel groups
 * at CURSOR_SCREEN_ADDR, the same bits in all four planes: the mask's pixels cleared, the data's set */
void draw_cursor_sprite(uint8_t *image, uint32_t plane_mask)
{
    int16_t rows = (int16_t)be16(image + CURSOR_HEIGHT);
    if (rows < 0)
        return;
    uint32_t shape = be32(image + CURSOR_SHAPE), at = be32(image + CURSOR_SCREEN_ADDR);
    unsigned shift = be16(image + CURSOR_X) & (PIXEL_GROUP - 1);
    uint16_t mask = (uint16_t)plane_mask;
    for (int16_t row = rows; row >= 0; row--, shape += 2, at += SCREEN_ROW_BYTES - PLANES * 2) {
        uint32_t data = ((uint32_t)(be16(image + shape) & mask) << 16) >> shift;
        uint32_t keep = ~(((uint32_t)(be16(image + shape + CURSOR_MASK_OFFSET) & mask) << 16) >> shift);
        for (int plane = 0; plane < PLANES; plane++, at += 2) {
            uint32_t pair = ((uint32_t)be16(image + at) << 16 | be16(image + at + PLANES * 2)) & keep;
            pair |= data;
            wr16(image + at + PLANES * 2, (uint16_t)pair);
            wr16(image + at, (uint16_t)(pair >> 16));
        }
    }
}

/* $26C88 (a VBL routine): while the cursor is shown, at the mouse -- unless neither it nor the front screen moved
 * -- the old background put back (only on the same screen), the right edge's plane mask and the bottom's row
 * count worked out, the new background saved and the cursor drawn; where and on which screen noted */
void mouse_cursor_vbl(uint8_t *image)
{
    if (!image[CURSOR_VISIBLE])
        return;
    int16_t x = (int16_t)be16(image + MOUSE_X), y = (int16_t)be16(image + MOUSE_Y);
    wr16(image + CURSOR_X, (uint16_t)x);
    wr16(image + CURSOR_Y, (uint16_t)y);
    if (be32(image + SCREEN_FRONT_PTR) == be32(image + CURSOR_DRAWN_SCREEN)) {
        if (x == (int16_t)be16(image + CURSOR_DRAWN_X) && y == (int16_t)be16(image + CURSOR_DRAWN_Y))
            return;
        restore_cursor_background(image);
    }
    uint32_t plane_mask = CURSOR_ALL_PLANES;
    int16_t past_right = (int16_t)(be16(image + CURSOR_X) - CURSOR_RIGHT_X);
    if (past_right > 0)
        plane_mask = be16(image + (CURSOR_EDGE_MASKS + (uint32_t)(int32_t)(int16_t)(past_right * 2)));
    wr16(image + CURSOR_HEIGHT, CURSOR_ROWS - 1);
    int16_t past_bottom = (int16_t)(be16(image + CURSOR_Y) - CURSOR_BOTTOM_Y);
    if (past_bottom > 0)
        wr16(image + CURSOR_HEIGHT, (uint16_t)(CURSOR_ROWS - 1 - past_bottom));
    save_cursor_background(image);
    draw_cursor_sprite(image, plane_mask);
    wr16(image + CURSOR_DRAWN_X, be16(image + CURSOR_X));
    wr16(image + CURSOR_DRAWN_Y, be16(image + CURSOR_Y));
    wr32(image + CURSOR_DRAWN_SCREEN, be32(image + SCREEN_FRONT_PTR));
}

/* the low word of `value` shifted left by `count` as lsl.w does it: the count taken mod 64, 16 or more clearing it */
static uint16_t lsl_word(int16_t value, uint16_t count)
{
    count &= LSL_COUNT_MASK;
    return count >= WORD_BITS ? 0 : (uint16_t)((uint16_t)value << count);
}

/* $267B4 (a VBL routine): the joystick / arrow keys' direction (KEY_MOUSE_DIRECTION's low four bits) moves the mouse
 * a step of the direction tables, shifted left by KEY_MOUSE_SPEED; then clamp_mouse_position, which it runs into */
void ikbd_vbl(uint8_t *image)
{
    uint16_t speed = be16(image + KEY_MOUSE_SPEED);
    uint32_t step = 2u * (image[KEY_MOUSE_DIRECTION] & KEY_MOUSE_DIRECTIONS);
    wr16(image + MOUSE_X, (uint16_t)(be16(image + MOUSE_X) + lsl_word((int16_t)be16(image + KEY_MOUSE_DX + step), speed)));
    wr16(image + MOUSE_Y, (uint16_t)(be16(image + MOUSE_Y) + lsl_word((int16_t)be16(image + KEY_MOUSE_DY + step), speed)));
    clamp_mouse_position(image);
}

/* $26D2E: the mouse centred and mouse_cursor_vbl hooked into the VBL queue (install_mouse_vbl_sv, by Supexec) */
void init_mouse_cursor(uint8_t *image)
{
    wr16(image + MOUSE_X, MOUSE_START_X);
    wr16(image + MOUSE_Y, MOUSE_START_Y);
    SUPEXEC(image, INSTALL_MOUSE_VBL_SV, install_mouse_vbl_sv);
}

/* $26D52: ...and unhooked (remove_mouse_vbl_sv, by Supexec) */
void remove_mouse_cursor(uint8_t *image)
{
    SUPEXEC(image, REMOVE_MOUSE_VBL_SV, remove_mouse_vbl_sv);
}
