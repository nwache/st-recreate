/* gfx module helpers, verified against the original by test/test_catalog.py (gen_batch4.py). */
#include "machine.h"
#include "gfx.h"
#include "fmp_at.h"

/* the drawing window as native data (batch 131: init_screens sets it), pinned; the image-model code here reads the same
 * words through CLIP_Y_MIN ... CLIP_X_MAX */
FMP_AT(0x2a6e0) int16_t clip_y_min;
FMP_AT(0x2a6e2) int16_t clip_y_max = CLIP_BOTTOM_EDGE;
FMP_AT(0x2a6e4) int16_t clip_x_min;
FMP_AT(0x2a6e6) int16_t clip_x_max = CLIP_RIGHT_EDGE;

/* $289C2 */
void nop_stub(uint8_t *image)
{
    (void)image;
}

/* $28982 */
void set_clip_y(uint8_t *image, int16_t y_min, int16_t y_max)
{
    wr16(image + CLIP_Y_MIN, (uint16_t)y_min);
    wr16(image + CLIP_Y_MAX, (uint16_t)y_max);
}

/* $2899A: muls.w, then ext.l -- the product's LOW word, sign-extended */
void set_clip_rows(uint8_t *image, int16_t top, int16_t bottom)
{
    wr32(image + CLIP_TOP_OFFSET, (uint32_t)(int32_t)(int16_t)(top * SCREEN_ROW_BYTES));
    wr32(image + CLIP_BOTTOM_OFFSET, (uint32_t)(int32_t)(int16_t)(bottom * SCREEN_ROW_BYTES));
}

/* $28636 (asm): `blocks` * 160 bytes from src to dst, front to back, 40 bytes at a time read before written (the
 * original's movem pair: an overlapping copy behaves the same); a dbf-counted word, so 0 blocks copies 65536 */
void copy_160_byte_blocks(uint8_t *image, uint32_t src, uint32_t dst, uint16_t blocks)
{
    uint32_t bytes = (blocks ? blocks : 0x10000u) * SCREEN_BLOCK_BYTES;
    for (uint32_t at = 0; at < bytes; at += MOVEM_CHUNK_BYTES) {
        uint32_t chunk[MOVEM_CHUNK_BYTES / sizeof(uint32_t)];   /* longs: even, so memcpy copies longs on the ST */
        __builtin_memcpy(chunk, image + (src + at), MOVEM_CHUNK_BYTES);
        __builtin_memcpy(image + (dst + at), chunk, MOVEM_CHUNK_BYTES);
    }
}

/* $28620 (asm): one screen, 200 blocks of 160 bytes (it enters copy_160_byte_blocks' loop) */
void copy_32000_bytes(uint8_t *image, uint32_t src, uint32_t dst)
{
    copy_160_byte_blocks(image, src, dst, SCREEN_ROWS);
}

/* $2868C (asm): the colour (0..15) of pixel (x, y) on the back screen: one bit from each plane word of its
 * 16-pixel group. The row and group offsets are summed in words (`asl.w`, `add.w`, `adda.w`), as the original's. */
uint32_t get_pixel(uint8_t *image, int16_t x, int16_t y)
{
    uint16_t offset = (uint16_t)((uint16_t)(y * SCREEN_ROW_BYTES) + (((uint16_t)x & (uint16_t)~(PIXEL_GROUP - 1)) >> 1));
    uint32_t group = be32(image + SCREEN_BACK_PTR) + (uint32_t)(int32_t)(int16_t)offset;
    uint16_t bit = (uint16_t)(PIXEL_GROUP - 1 - (x & (PIXEL_GROUP - 1)));
    uint32_t colour = 0;
    for (uint32_t plane = 0; plane < PLANES; plane++)
        if (be16(image + group + 2 * plane) & (1u << bit))
            colour |= 1u << plane;
    return colour;
}

/* the sprite at `header` flipped left-right IN PLACE, its SPRITE_MIRRORED bit toggled: each row's groups in
 * reverse order, every plane word bit-reversed (two BIT_REVERSE_TABLE bytes, swapped), built in
 * MIRROR_ROW_BUFFER and copied back */
static void mirror_sprite(uint8_t *image, uint32_t header)
{
    image[header] ^= SPRITE_MIRRORED;
    uint32_t groups = image[header] & SPRITE_GROUPS_MASK, rows = image[header + 1];
    uint32_t row = header + 2, row_bytes = groups * GROUP_BYTES;
    for (uint32_t r = 0; r < rows; r++, row += row_bytes) {
        uint32_t out = MIRROR_ROW_BUFFER;
        for (uint32_t group = row + row_bytes; group > row; group -= GROUP_BYTES)
            for (uint32_t word = group - GROUP_BYTES; word < group; word += 2) {
                image[out++] = image[BIT_REVERSE_TABLE + image[word + 1]];
                image[out++] = image[BIT_REVERSE_TABLE + image[word]];
            }
        for (uint32_t at = 0; at < row_bytes; at++)
            image[row + at] = image[MIRROR_ROW_BUFFER + at];
    }
}

/* four plane words onto the screen group at `at` through their transparency mask (where all four are 0) */
static void store_masked(uint8_t *image, uint32_t at, const uint16_t planes[PLANES])
{
    uint16_t keep = (uint16_t)~(planes[0] | planes[1] | planes[2] | planes[3]);
    for (uint32_t plane = 0; plane < PLANES; plane++)
        wr16(image + at + 2 * plane, (uint16_t)((be16(image + at + 2 * plane) & keep) | planes[plane]));
}

/* the original's blitter (blit_sprite_clipped below, $2832A, its register entry): last_row + 1 rows of last_group + 1 groups from
 * src to dst, the first group's planes ANDed with the left mask and the last's with the right, shifted right
 * by (16 - shift) & 15 pixels (the bits pushed out carried into the next group, which the row ends with).
 * Opaque stores the planes as they are (unshifted: all of them, masks ignored; shifted: all but the carry
 * group). With one group the masks merge -- into the globals, except on the unshifted transparent path. */
static void blit_sprite(uint8_t *image, uint32_t dst, uint32_t src, int16_t shift, int16_t last_group, int16_t last_row,
                        int opaque)
{
    uint16_t left = be16(image + SPRITE_LEFT_MASK), right = be16(image + SPRITE_RIGHT_MASK);
    if (last_group == 0) {
        left = right = (uint16_t)(left & right);
        if (shift) {
            wr16(image + SPRITE_LEFT_MASK, left);
            wr16(image + SPRITE_RIGHT_MASK, right);
        }
    }
    for (int16_t row = 0; row <= last_row; row++, dst += SCREEN_ROW_BYTES) {
        uint16_t carry[PLANES] = {0}, mask = left;
        uint32_t at = dst;
        for (int16_t group = last_group; group >= 0; group--, at += GROUP_BYTES, mask = 0xffff) {
            if (opaque && !shift) {
                for (uint32_t byte = 0; byte < GROUP_BYTES; byte++)
                    image[at + byte] = image[src++];
                continue;
            }
            if (group == 0)
                mask = right;
            uint16_t planes[PLANES];
            for (uint32_t plane = 0; plane < PLANES; plane++, src += 2) {
                uint32_t wide = (uint32_t)(be16(image + src) & mask) << shift;
                planes[plane] = shift ? (uint16_t)((wide >> 16) | carry[plane]) : (uint16_t)wide;
                carry[plane] = (uint16_t)wide;
            }
            if (opaque)
                for (uint32_t plane = 0; plane < PLANES; plane++)
                    wr16(image + at + 2 * plane, planes[plane]);
            else
                store_masked(image, at, planes);
        }
        if (shift)
            store_masked(image, at, carry);
        src += (uint32_t)(int32_t)(int16_t)be16(image + SPRITE_SOURCE_SKIP);
    }
}

/* $2832A (glue: a0 dst, a1 src, a2 last group, a3 last row, d4 the shift, d5 bit 14 opaque): blit_sprite by its
 * registers */
void blit_sprite_clipped(uint8_t *image, uint32_t dst, uint32_t src, int16_t last_group, int16_t last_row, int16_t shift,
                         uint32_t flags)
{
    blit_sprite(image, dst, src, shift, last_group, last_row, flags & SPRITE_OPAQUE);
}

/* a - b in words as `sub.w` computes it: the true difference, whose sign `ble` / `bge` test (N ^ V); the
 * callers keep only its low word (word_of) for what follows */
static int32_t word_difference(int32_t a, int32_t b)
{
    return (int32_t)(int16_t)a - (int32_t)(int16_t)b;
}

static int16_t word_of(int32_t value)
{
    return (int16_t)value;
}

/* draw_sprite / draw_sprite_bottom: the sprite clipped to the window -- rows CLIP_Y_MIN .. CLIP_Y_MAX - 1,
 * columns from CLIP_X_MIN through CLIP_X_MAX (a sprite starting at CLIP_X_MAX is refused) -- whole rows off the
 * top and bottom, whole groups off the sides plus SPRITE_LEFT/RIGHT_MASK for the partial ones; mirrored in
 * place first when its SPRITE_MIRRORED bit disagrees with the index's sign, then blitted. The arithmetic is in
 * words, as the original's, and each test branches on the true sign of its subtraction (word_difference). */
static void draw_sprite_at(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank, int bottom)
{
    uint32_t dst = screen + (uint32_t)(int32_t)(int16_t)((int16_t)(x & (int16_t)~(PIXEL_GROUP - 1)) >> 1);
    int16_t shift = (int16_t)(-x & (PIXEL_GROUP - 1));
    uint32_t header = bank + be32(image + (bank + (uint32_t)(int32_t)(int16_t)(index * SPRITE_INDEX_SCALE)));
    int16_t groups = image[header] & SPRITE_GROUPS_MASK, width = (int16_t)(groups << 4), rows = image[header + 1];
    uint32_t src = header + 2;
    if (bottom)
        y = (int16_t)(y - rows + 1);
    int32_t room = word_difference(be16(image + CLIP_Y_MAX), y);
    if (room <= 0)
        return;
    if (word_of(room) < rows)
        rows = word_of(room);
    int32_t above = word_difference(y, be16(image + CLIP_Y_MIN));
    if (above < 0) {
        int16_t skipped = (int16_t)-word_of(above);
        int32_t left = word_difference(rows, skipped);
        if (left <= 0)
            return;
        rows = word_of(left);
        src += (uint32_t)((uint16_t)width >> 1) * (uint16_t)skipped;
        y = (int16_t)be16(image + CLIP_Y_MIN);
    }
    dst += (uint32_t)(int32_t)(int16_t)(y * SCREEN_ROW_BYTES);
    wr16(image + SPRITE_SOURCE_SKIP, 0);
    wr16(image + SPRITE_CLIP_SPARE, 0);
    wr16(image + SPRITE_LEFT_MASK, 0xffff);
    wr16(image + SPRITE_RIGHT_MASK, 0xffff);
    int32_t difference = word_difference(be16(image + CLIP_X_MIN), x);
    int16_t cut = word_of(difference);
    if (difference > 0) {
        wr16(image + SPRITE_LEFT_MASK, be16(image + LEFT_CLIP_MASKS + 2u * (uint32_t)(cut & (PIXEL_GROUP - 1))));
        uint16_t skip = (uint16_t)(((uint16_t)cut & (uint16_t)~(PIXEL_GROUP - 1)) >> 1);
        wr16(image + SPRITE_SOURCE_SKIP, skip);
        src += (uint32_t)(int32_t)(int16_t)skip;
        dst += (uint32_t)(int32_t)(int16_t)skip;
        difference = word_difference(groups, skip >> 3);
        if (difference <= 0)
            return;
        groups = word_of(difference);
    }
    if (x >= (int16_t)be16(image + CLIP_X_MAX))
        return;
    difference = word_difference((int16_t)(x + width - 1), be16(image + CLIP_X_MAX));
    cut = word_of(difference);
    if (difference > 0) {
        wr16(image + SPRITE_RIGHT_MASK, be16(image + RIGHT_CLIP_MASKS + 2u * (uint32_t)(cut & (PIXEL_GROUP - 1))));
        uint16_t skip = (uint16_t)(((uint16_t)cut & (uint16_t)~(PIXEL_GROUP - 1)) >> 1);
        wr16(image + SPRITE_SOURCE_SKIP, (uint16_t)(be16(image + SPRITE_SOURCE_SKIP) + skip));
        difference = word_difference(groups, skip >> 3);
        if (difference <= 0)
            return;
        groups = word_of(difference);
    }
    if (--groups < 0 || --rows < 0)
        return;
    if (((int16_t)(int8_t)image[header] ^ index) < 0)
        mirror_sprite(image, header);
    blit_sprite(image, dst, src, shift, groups, rows, index & SPRITE_OPAQUE);
}

/* $2810C (asm): the sprite with its top-left corner at (x, y) */
void draw_sprite(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank)
{
    draw_sprite_at(image, index, x, y, screen, bank, 0);
}

/* $28156 (asm): the same with y its bottom row */
void draw_sprite_bottom(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank)
{
    draw_sprite_at(image, index, x, y, screen, bank, 1);
}

/* the screen's two plane pairs at `at` under `mask`: kept where it is clear, the colour's where it is set */
static void fill_group(uint8_t *image, uint32_t at, uint32_t mask, uint32_t planes01, uint32_t planes23)
{
    wr32(image + at, (be32(image + at) & ~mask) | (planes01 & mask));
    wr32(image + at + PLANE_PAIR_BYTES, (be32(image + at + PLANE_PAIR_BYTES) & ~mask) | (planes23 & mask));
}

/* The span code fill_rect and draw_hline each carry a copy of: its displacement table, the bra.s byte it
 * rewrites, its left / right mask tables and its colour planes */
struct span_code {
    uint32_t displacements, branch, left_masks, right_masks, colour_planes;
};

/* columns x0..x1 (already clipped, x1 > x0) of `rows` rows from y: the first and last groups masked, the ones
 * between stored whole. The original reaches those through a `bra.s` into an unrolled run, rewriting its
 * displacement byte for the span -- a byte of memory, so the C writes it too. The row offset is `mulu` then
 * `adda.w`: a word, sign-extended. Spans past 19 groups (a window wider than the screen) would take the
 * displacement from the code after the table; the C assumes none. */
static void fill_spans(uint8_t *image, const struct span_code *code, int16_t x0, int16_t y, int16_t x1, uint16_t rows,
                       int16_t colour)
{
    uint32_t row = be32(image + SCREEN_BACK_PTR) + (uint32_t)(int32_t)(int16_t)(uint16_t)((uint16_t)y * SCREEN_ROW_BYTES)
                   + (uint32_t)(int32_t)(int16_t)(((uint16_t)x0 & (uint16_t)~(PIXEL_GROUP - 1)) >> 1);
    int16_t span = (int16_t)(((uint16_t)x1 >> 4) - ((uint16_t)x0 >> 4));
    uint32_t left = be32(image + code->left_masks + FILL_MASK_BYTES * (uint32_t)(x0 & (PIXEL_GROUP - 1)));
    uint32_t right = be32(image + code->right_masks + FILL_MASK_BYTES * (uint32_t)(x1 & (PIXEL_GROUP - 1)));
    uint32_t colour_planes = code->colour_planes + (uint32_t)(int32_t)(int16_t)(uint16_t)((uint16_t)colour << FILL_COLOUR_SHIFT);
    uint32_t planes01 = be32(image + colour_planes), planes23 = be32(image + colour_planes + PLANE_PAIR_BYTES);
    if (span)
        image[code->branch] = image[code->displacements + (uint32_t)(int32_t)span];
    else
        left &= right;                                  /* one group: both masks on it */
    for (; rows; rows--, row += SCREEN_ROW_BYTES) {
        fill_group(image, row, left, planes01, planes23);
        if (!span)
            continue;
        uint32_t at = row + GROUP_BYTES;
        for (int16_t middle = 1; middle < span; middle++, at += GROUP_BYTES)
            fill_group(image, at, 0xffffffffu, planes01, planes23);
        fill_group(image, at, right, planes01, planes23);
    }
}

/* $286DC (asm): columns x0..x1 of rows y0..y1, both ends included, clipped to the window (CLIP_X_MIN ..
 * CLIP_X_MAX, CLIP_Y_MIN .. CLIP_Y_MAX) and refused when that leaves x1 <= x0 or y1 <= y0 */
void fill_rect(uint8_t *image, int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour)
{
    const struct span_code code = {FILL_SPAN_DISPLACEMENTS, FILL_SPAN_BRANCH, FILL_LEFT_MASKS, FILL_RIGHT_MASKS, FILL_COLOUR_PLANES};
    if (x0 < (int16_t)be16(image + CLIP_X_MIN))
        x0 = (int16_t)be16(image + CLIP_X_MIN);
    if (x1 > (int16_t)be16(image + CLIP_X_MAX))
        x1 = (int16_t)be16(image + CLIP_X_MAX);
    if (y0 < (int16_t)be16(image + CLIP_Y_MIN))
        y0 = (int16_t)be16(image + CLIP_Y_MIN);
    if (y1 > (int16_t)be16(image + CLIP_Y_MAX))
        y1 = (int16_t)be16(image + CLIP_Y_MAX);
    if (x1 <= x0 || y1 <= y0)
        return;
    fill_spans(image, &code, x0, y0, x1, (uint16_t)((uint16_t)(y1 - y0) + 1u), colour);
}

/* $27E96 (asm): columns x0..x1 of row y, the columns clipped as fill_rect's (refused when x1 <= x0) but the row
 * CLAMPED into the window, never refused */
void draw_hline(uint8_t *image, int16_t x0, int16_t y, int16_t x1, int16_t colour)
{
    const struct span_code code = {HLINE_SPAN_DISPLACEMENTS, HLINE_SPAN_BRANCH, HLINE_LEFT_MASKS, HLINE_RIGHT_MASKS, HLINE_COLOUR_PLANES};
    if (x0 < (int16_t)be16(image + CLIP_X_MIN))
        x0 = (int16_t)be16(image + CLIP_X_MIN);
    if (x1 > (int16_t)be16(image + CLIP_X_MAX))
        x1 = (int16_t)be16(image + CLIP_X_MAX);
    if (y < (int16_t)be16(image + CLIP_Y_MIN))
        y = (int16_t)be16(image + CLIP_Y_MIN);
    if (y > (int16_t)be16(image + CLIP_Y_MAX))
        y = (int16_t)be16(image + CLIP_Y_MAX);
    if (x1 <= x0)
        return;
    fill_spans(image, &code, x0, y, x1, 1, colour);
}

/* $2896A (unnamed in the original's symbol-less listing until now): the horizontal clip, as set_clip_y */
void set_clip_x(uint8_t *image, int16_t x_min, int16_t x_max)
{
    wr16(image + CLIP_X_MIN, (uint16_t)x_min);
    wr16(image + CLIP_X_MAX, (uint16_t)x_max);
}

/* where (x, y) lies outside the clip window, an OUT_* set (both edges inclusive) */
static int16_t outcode(const uint8_t *image, int16_t x, int16_t y)
{
    int16_t code = 0;
    if (x < (int16_t)be16(image + CLIP_X_MIN))
        code = OUT_LEFT;
    if (x > (int16_t)be16(image + CLIP_X_MAX))
        code |= OUT_RIGHT;
    if (y < (int16_t)be16(image + CLIP_Y_MIN))
        code |= OUT_ABOVE;
    if (y > (int16_t)be16(image + CLIP_Y_MAX))
        code |= OUT_BELOW;
    return code;
}

/* divs.w: the quotient's word; on overflow the register is left as it was, so the dividend's low word */
static int16_t divs_word(int32_t dividend, int16_t divisor)
{
    int32_t quotient = dividend / divisor;
    return (int16_t)(quotient < INT16_MIN || quotient > INT16_MAX ? dividend : quotient);
}

/* one pixel, bit `bit` of the byte at `at` in each plane, set or cleared as the colour's patch says */
static void plot_line_pixel(uint8_t *image, uint32_t patch, uint32_t at, int16_t bit)
{
    static const uint8_t opcode_low[PLANES] = {1, 3, 7, 11};   /* the four ops' low opcode bytes within the patch */
    for (int plane = 0; plane < PLANES; plane++) {
        uint8_t *byte = &image[at + 2u * (uint32_t)plane];
        if (image[patch + opcode_low[plane]] & BSET_BIT)
            *byte |= (uint8_t)(1u << bit);
        else
            *byte &= (uint8_t)~(1u << bit);
    }
}

/* one pixel to the right: the bit index down, past 0 to the next byte (odd byte, then the next group's even) */
static void line_step_right(int16_t *bit, int16_t *byte_step, uint32_t *at)
{
    if (--*bit < 0) {
        *bit = BYTE_TOP_BIT;
        *byte_step ^= TO_ODD_BYTE ^ TO_NEXT_GROUP;
        *at += (uint32_t)*byte_step;
    }
}

/* $27B04 (asm): Cohen-Sutherland against the clip window -- the outside point moved to the edge of its highest
 * outcode bit, by muls/divs.w, until both are in (or both share a side: nothing drawn) -- then Bresenham, left to
 * right. The colour's four plane ops are copied over the plot code of the loop used (self-modifying, so the C
 * writes them too); one loop per steep/flat and up/down. Arithmetic is the original's words throughout. */
void draw_line(uint8_t *image, int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour)
{
    int16_t out0 = outcode(image, x0, y0), out1 = outcode(image, x1, y1);
    while (out0 | out1) {
        if (out0 & out1)
            return;
        int16_t out = out0 ? out0 : out1, dx = (int16_t)(x1 - x0), dy = (int16_t)(y1 - y0), x, y;
        if (out & (OUT_ABOVE | OUT_BELOW)) {
            y = (int16_t)be16(image + (out & OUT_BELOW ? CLIP_Y_MAX : CLIP_Y_MIN));
            x = (int16_t)(x0 + divs_word((int32_t)(int16_t)(y - y0) * dx, dy));
        } else {
            x = (int16_t)be16(image + (out & OUT_RIGHT ? CLIP_X_MAX : CLIP_X_MIN));
            y = (int16_t)(y0 + divs_word((int32_t)(int16_t)(x - x0) * dy, dx));
        }
        if (out0) {
            x0 = x, y0 = y, out0 = outcode(image, x, y);
        } else {
            x1 = x, y1 = y, out1 = outcode(image, x, y);
        }
    }
    uint32_t patch = LINE_PLOT_PATCHES + LINE_PATCH_STRIDE * (uint32_t)(colour & 15);
    int16_t dx = (int16_t)(x1 - x0);
    if (dx < 0) {
        int16_t swap_x = x0, swap_y = y0;
        dx = (int16_t)-dx, x0 = x1, y0 = y1, x1 = swap_x, y1 = swap_y;
    }
    int16_t dy = (int16_t)(y1 - y0), row_step = SCREEN_ROW_BYTES;
    if (dy < 0)
        dy = (int16_t)-dy, row_step = -SCREEN_ROW_BYTES;
    uint32_t at = be32(image + SCREEN_BACK_PTR)
                  + (uint32_t)(int32_t)(int16_t)(uint16_t)((uint16_t)y0 * SCREEN_ROW_BYTES + (((uint16_t)x0 & (uint16_t)~(PIXEL_GROUP - 1)) >> 1));
    int16_t bit = (int16_t)(BYTE_TOP_BIT - (x0 & BYTE_TOP_BIT)), byte_step = TO_NEXT_GROUP;
    if (x0 & PIXELS_PER_BYTE)
        byte_step = TO_ODD_BYTE, at++;
    int steep = dy >= dx, up = row_step < 0;
    uint32_t loop = steep ? (up ? LINE_PLOT_UP_STEEP : LINE_PLOT_DOWN_STEEP) : (up ? LINE_PLOT_UP_FLAT : LINE_PLOT_DOWN_FLAT);
    for (uint32_t byte = 0; byte < LINE_PATCH_BYTES; byte++)
        image[loop + byte] = image[patch + byte];
    int16_t error = (int16_t)((uint16_t)(steep ? dx : dy) >> 1);
    plot_line_pixel(image, patch, at, bit);
    for (uint16_t steps = (uint16_t)(steep ? dy : dx); steps; steps--) {
        if (steep) {
            at += (uint32_t)(int32_t)row_step;
            error = (int16_t)(error + dx);
            if (error >= dy) {
                error = (int16_t)(error - dy);
                line_step_right(&bit, &byte_step, &at);
            }
        } else {
            line_step_right(&bit, &byte_step, &at);
            error = (int16_t)(error + dy);
            if (error >= dx) {
                error = (int16_t)(error - dx);
                at += (uint32_t)(int32_t)row_step;
            }
        }
        plot_line_pixel(image, patch, at, bit);
    }
}

/* $27A88: the outline -- top and bottom by draw_hline (x0..x1), the sides by draw_line (y0..y1) */
void draw_rect(uint8_t *image, int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour)
{
    draw_hline(image, x0, y0, x1, colour);
    draw_hline(image, x0, y1, x1, colour);
    draw_line(image, x0, y0, x0, y1, colour);
    draw_line(image, x1, y0, x1, y1, colour);
}

/* the fast path's test: `width` columns from x, group-aligned, and TILE_ROWS rows from y, all inside the window */
static int tile_fits(const uint8_t *image, int16_t x, int16_t y, int16_t width)
{
    return x >= (int16_t)be16(image + CLIP_X_MIN) && (int16_t)(x + width - 1) <= (int16_t)be16(image + CLIP_X_MAX)
           && !(x & (PIXEL_GROUP - 1)) && y >= (int16_t)be16(image + CLIP_Y_MIN)
           && (int16_t)(y + TILE_ROWS - 1) <= (int16_t)be16(image + CLIP_Y_MAX);
}

/* the tile's data (past its header) and the screen byte of its top left */
static void tile_addresses(const uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank,
                           uint32_t *source, uint32_t *target)
{
    *source = bank + be32(image + (bank + (uint32_t)(int32_t)(int16_t)(index * 4))) + TILE_HEADER_BYTES;
    *target = screen + (uint32_t)(int32_t)(int16_t)((int16_t)(x & (int16_t)~(PIXEL_GROUP - 1)) >> 1)
              + (uint32_t)(int32_t)(int16_t)(uint16_t)((uint16_t)y * SCREEN_ROW_BYTES);
}

/* one 16-px group: the screen's bits under `keep` kept, the tile's ORed over them */
static void tile_group(uint8_t *image, uint32_t target, uint32_t source, uint32_t keep)
{
    for (uint32_t pair = 0; pair < GROUP_BYTES; pair += 4)
        wr32(image + target + pair, (be32(image + target + pair) & keep) | be32(image + source + pair));
}

/* $16062 (asm): a 32x32 tile, its rows 0-7 and 24-31 masked (TILE32_TOP/BOTTOM_MASKS, a long per group) and the
 * middle stored whole, when tile_fits; otherwise the generic sprite routine, through the DATA jump vector */
void draw_tile32_aligned(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank)
{
    if (!tile_fits(image, x, y, 2 * PIXEL_GROUP)) {
        draw_sprite(image, index, x, y, screen, bank);
        return;
    }
    uint32_t source, target;
    tile_addresses(image, index, x, y, screen, bank, &source, &target);
    for (int row = 0; row < TILE_ROWS; row++, source += 2 * GROUP_BYTES, target += SCREEN_ROW_BYTES) {
        int masked = row < TILE32_MASKED_ROWS || row >= TILE_ROWS - TILE32_MASKED_ROWS;
        uint32_t masks = row < TILE32_MASKED_ROWS ? TILE32_TOP_MASKS + 8u * (uint32_t)row
                                                  : TILE32_BOTTOM_MASKS + 8u * (uint32_t)(row - (TILE_ROWS - TILE32_MASKED_ROWS));
        for (uint32_t group = 0; group < 2; group++)
            tile_group(image, target + GROUP_BYTES * group, source + GROUP_BYTES * group, masked ? be32(image + masks + 4 * group) : 0);
    }
}

/* $16138 (asm): its 16-px twin, every row masked (TILE16_MASKS) */
void draw_tile16_aligned(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank)
{
    if (!tile_fits(image, x, y, PIXEL_GROUP)) {
        draw_sprite(image, index, x, y, screen, bank);
        return;
    }
    uint32_t source, target;
    tile_addresses(image, index, x, y, screen, bank, &source, &target);
    for (uint32_t row = 0; row < TILE_ROWS; row++, source += GROUP_BYTES, target += SCREEN_ROW_BYTES)
        tile_group(image, target, source, be32(image + TILE16_MASKS + 4 * row));
}
