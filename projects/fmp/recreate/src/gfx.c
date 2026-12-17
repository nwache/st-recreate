/* gfx module: the drawing primitives, verified against the original on the target (make test; gen_batch4.py and the
 * drawing batches). Native (batch 137): the window, the sprite clip state and the tables are defined here, pinned
 * (include/fmp_at.h), initializers FULL.PRG's. What the original wrote into its own code -- fill_rect's and
 * draw_hline's `bra.s` displacement, the colour's plot instructions over draw_line's loops -- is no longer written:
 * the C does not run that code (test_splice leaves those bytes out, STATUS.md "step 13"). */
#include <stddef.h>
#include "machine.h"
#include "gfx.h"
#include "fmp_at.h"
#include "screen.h"
#include "ste.h"

#ifndef FMP_PINNED
uint16_t screen_stride = SCREEN_ROW_BYTES;       /* include/gfx.h */
#endif

/* the drawing window (init_screens sets it) */
FMP_AT(0x2a6e0) int16_t clip_y_min;
FMP_AT(0x2a6e2) int16_t clip_y_max = CLIP_BOTTOM_EDGE;
FMP_AT(0x2a6e4) int16_t clip_x_min;
FMP_AT(0x2a6e6) int16_t clip_x_max = CLIP_RIGHT_EDGE;
/* set_clip_rows' byte offsets, longs in the original's TEXT */
FMP_AT(0x27294) int32_t clip_top_offset = 0;
FMP_AT(0x27298) int32_t clip_bottom_offset = 32768;
/* draw_sprite's side clips: the source bytes a row skips, a word it zeroes, the first and last plane words' masks */
FMP_AT(0x2a6e8) int16_t sprite_source_skip;
FMP_AT(0x2a6ea) uint16_t sprite_clip_spare;
FMP_AT(0x2a6ec) uint16_t sprite_left_mask;
FMP_AT(0x2a6ee) uint16_t sprite_right_mask;
FMP_AT(0x2a6f0) const uint16_t right_clip_masks[PIXEL_GROUP] = {
    0xffff, 0xfffe, 0xfffc, 0xfff8, 0xfff0, 0xffe0, 0xffc0, 0xff80,
    0xff00, 0xfe00, 0xfc00, 0xf800, 0xf000, 0xe000, 0xc000, 0x8000,
};
FMP_AT(0x2a710) const uint16_t left_clip_masks[PIXEL_GROUP] = {
    0xffff, 0x7fff, 0x3fff, 0x1fff, 0x0fff, 0x07ff, 0x03ff, 0x01ff,
    0x00ff, 0x007f, 0x003f, 0x001f, 0x000f, 0x0007, 0x0003, 0x0001,
};
FMP_AT(0x2a730) const uint8_t bit_reverse_table[BYTE_VALUES] = {
    0x00, 0x80, 0x40, 0xc0, 0x20, 0xa0, 0x60, 0xe0, 0x10, 0x90, 0x50, 0xd0, 0x30, 0xb0, 0x70, 0xf0,
    0x08, 0x88, 0x48, 0xc8, 0x28, 0xa8, 0x68, 0xe8, 0x18, 0x98, 0x58, 0xd8, 0x38, 0xb8, 0x78, 0xf8,
    0x04, 0x84, 0x44, 0xc4, 0x24, 0xa4, 0x64, 0xe4, 0x14, 0x94, 0x54, 0xd4, 0x34, 0xb4, 0x74, 0xf4,
    0x0c, 0x8c, 0x4c, 0xcc, 0x2c, 0xac, 0x6c, 0xec, 0x1c, 0x9c, 0x5c, 0xdc, 0x3c, 0xbc, 0x7c, 0xfc,
    0x02, 0x82, 0x42, 0xc2, 0x22, 0xa2, 0x62, 0xe2, 0x12, 0x92, 0x52, 0xd2, 0x32, 0xb2, 0x72, 0xf2,
    0x0a, 0x8a, 0x4a, 0xca, 0x2a, 0xaa, 0x6a, 0xea, 0x1a, 0x9a, 0x5a, 0xda, 0x3a, 0xba, 0x7a, 0xfa,
    0x06, 0x86, 0x46, 0xc6, 0x26, 0xa6, 0x66, 0xe6, 0x16, 0x96, 0x56, 0xd6, 0x36, 0xb6, 0x76, 0xf6,
    0x0e, 0x8e, 0x4e, 0xce, 0x2e, 0xae, 0x6e, 0xee, 0x1e, 0x9e, 0x5e, 0xde, 0x3e, 0xbe, 0x7e, 0xfe,
    0x01, 0x81, 0x41, 0xc1, 0x21, 0xa1, 0x61, 0xe1, 0x11, 0x91, 0x51, 0xd1, 0x31, 0xb1, 0x71, 0xf1,
    0x09, 0x89, 0x49, 0xc9, 0x29, 0xa9, 0x69, 0xe9, 0x19, 0x99, 0x59, 0xd9, 0x39, 0xb9, 0x79, 0xf9,
    0x05, 0x85, 0x45, 0xc5, 0x25, 0xa5, 0x65, 0xe5, 0x15, 0x95, 0x55, 0xd5, 0x35, 0xb5, 0x75, 0xf5,
    0x0d, 0x8d, 0x4d, 0xcd, 0x2d, 0xad, 0x6d, 0xed, 0x1d, 0x9d, 0x5d, 0xdd, 0x3d, 0xbd, 0x7d, 0xfd,
    0x03, 0x83, 0x43, 0xc3, 0x23, 0xa3, 0x63, 0xe3, 0x13, 0x93, 0x53, 0xd3, 0x33, 0xb3, 0x73, 0xf3,
    0x0b, 0x8b, 0x4b, 0xcb, 0x2b, 0xab, 0x6b, 0xeb, 0x1b, 0x9b, 0x5b, 0xdb, 0x3b, 0xbb, 0x7b, 0xfb,
    0x07, 0x87, 0x47, 0xc7, 0x27, 0xa7, 0x67, 0xe7, 0x17, 0x97, 0x57, 0xd7, 0x37, 0xb7, 0x77, 0xf7,
    0x0f, 0x8f, 0x4f, 0xcf, 0x2f, 0xaf, 0x6f, 0xef, 0x1f, 0x9f, 0x5f, 0xdf, 0x3f, 0xbf, 0x7f, 0xff,
};
FMP_AT(0x2a830) uint8_t mirror_row_buffer[MIRROR_ROW_BYTES];
/* fill_rect's span tables (draw_hline carries an identical copy, at $27FC8, which the C does not need): the first and
 * last groups' masks by x & 15 (each word mask twice, for the two plane pairs), and each colour's four plane words */
FMP_AT(0x28820) const uint32_t fill_left_masks[PIXEL_GROUP] = {
    0xffffffff, 0x7fff7fff, 0x3fff3fff, 0x1fff1fff, 0x0fff0fff, 0x07ff07ff, 0x03ff03ff, 0x01ff01ff,
    0x00ff00ff, 0x007f007f, 0x003f003f, 0x001f001f, 0x000f000f, 0x00070007, 0x00030003, 0x00010001,
};
FMP_AT(0x28860) const uint32_t fill_right_masks[PIXEL_GROUP] = {
    0x80008000, 0xc000c000, 0xe000e000, 0xf000f000, 0xf800f800, 0xfc00fc00, 0xfe00fe00, 0xff00ff00,
    0xff80ff80, 0xffc0ffc0, 0xffe0ffe0, 0xfff0fff0, 0xfff8fff8, 0xfffcfffc, 0xfffefffe, 0xffffffff,
};
FMP_AT(0x288a0) const uint32_t fill_colour_planes[COLOURS][PLANES / 2] = {
    {0x00000000, 0x00000000}, {0xffff0000, 0x00000000}, {0x0000ffff, 0x00000000}, {0xffffffff, 0x00000000},
    {0x00000000, 0xffff0000}, {0xffff0000, 0xffff0000}, {0x0000ffff, 0xffff0000}, {0xffffffff, 0xffff0000},
    {0x00000000, 0x0000ffff}, {0xffff0000, 0x0000ffff}, {0x0000ffff, 0x0000ffff}, {0xffffffff, 0x0000ffff},
    {0x00000000, 0xffffffff}, {0xffff0000, 0xffffffff}, {0x0000ffff, 0xffffffff}, {0xffffffff, 0xffffffff},
};
/* the aligned tile blitters' masks (in TEXT): per masked row a long per group, the screen bits kept */
FMP_AT(0x1623c) const uint32_t tile32_top_masks[TILE32_MASKED_ROWS][2] = {
    {0xfffefffe, 0x7fff7fff}, {0xfff8fff8, 0x1fff1fff}, {0xffe0ffe0, 0x07ff07ff}, {0xff80ff80, 0x01ff01ff},
    {0xfe00fe00, 0x007f007f}, {0xf800f800, 0x001f001f}, {0xe000e000, 0x00070007}, {0x80008000, 0x00010001},
};
FMP_AT(0x1627c) const uint32_t tile32_bottom_masks[TILE32_MASKED_ROWS][2] = {
    {0x80008000, 0x00010001}, {0xe000e000, 0x00070007}, {0xf800f800, 0x001f001f}, {0xfe00fe00, 0x007f007f},
    {0xff80ff80, 0x01ff01ff}, {0xffe0ffe0, 0x07ff07ff}, {0xfff8fff8, 0x1fff1fff}, {0xfffefffe, 0x7fff7fff},
};
FMP_AT(0x1633c) const uint32_t tile16_masks[TILE_ROWS] = {
    0xfffefffe, 0xfff9fff9, 0xffe7ffe7, 0xff9fff9f, 0xfe7ffe7f, 0xf9fff9ff, 0xe7ffe7ff, 0x9fff9fff,
    0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff,
    0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff, 0x7fff7fff,
    0x9fff9fff, 0xe7ffe7ff, 0xf9fff9ff, 0xfe7ffe7f, 0xff9fff9f, 0xffe7ffe7, 0xfff9fff9, 0xfffefffe,
};

#ifdef FMP_PINNED
/* row y's byte offset on the screen, as the original's word product (`mulu.w` / `muls.w`, the low word kept) */
static uint16_t row_bytes(int16_t y)
{
    return (uint16_t)((uint16_t)y * SCREEN_ROW_BYTES);
}
#endif

/* pixel (y, x's group byte `group`)'s offset on the drawing target: the original sums the two in a word (`add.w`,
 * then `adda.w`) */
static int32_t pixel_offset(int16_t y, uint16_t group)
{
#ifndef FMP_PINNED
    return screen_row_offset(y) + group;
#else
    return (int16_t)(uint16_t)(row_bytes(y) + group);
#endif
}

/* x's 16-pixel group's byte offset in a row, from the unsigned word (`and.w; lsr.w`) */
static uint16_t group_bytes(uint16_t x)
{
    return (uint16_t)((x & (uint16_t)~(PIXEL_GROUP - 1)) >> 1);
}

/* ...the same from the signed word (`and.w; asr.w`): draw_sprite's and the tiles' x may be negative */
static int16_t group_offset(int16_t x)
{
    return (int16_t)((int16_t)(x & (int16_t)~(PIXEL_GROUP - 1)) >> 1);
}

/* $289C2 */
void nop_stub(void)
{
}

/* $28982 */
void set_clip_y(int16_t y_min, int16_t y_max)
{
    clip_y_min = y_min;
    clip_y_max = y_max;
}

/* $2899A: muls.w, then ext.l -- the product's LOW word, sign-extended */
void set_clip_rows(int16_t top, int16_t bottom)
{
#ifndef FMP_PINNED
    clip_top_offset = screen_row_offset(top);   /* the drawing target's rows (include/gfx.h) */
    clip_bottom_offset = screen_row_offset(bottom);
#else
    clip_top_offset = (int16_t)row_bytes(top);
    clip_bottom_offset = (int16_t)row_bytes(bottom);
#endif
}

/* $28636 (asm): `blocks` * 160 bytes from src to dst, front to back, 40 bytes at a time read before written (the
 * original's movem pair: an overlapping copy behaves the same); a dbf-counted word, so 0 blocks copies 65536 */
#ifndef __m68k__
typedef uint32_t __attribute__((may_alias)) screen_long;   /* the screens are bytes, copied as longs */
#endif

void copy_160_byte_blocks(const uint8_t *src, uint8_t *dst, uint16_t blocks)
{
    /* The copy is the game's hottest loop (a whole screen per step of the intro's scroll; a memcpy to a buffer and back
     * made it eleven times the original's cycles, STATUS.md "Speed on the ST"). Either way the chunk's ten longs are all
     * read before any is written, so an overlapping copy behaves as the original's. */
#ifdef FMP_STE
    if (blocks && ste_blit_copy(src, dst, (uint32_t)blocks * SCREEN_BLOCK_BYTES))   /* the release build on an STE */
        return;
#endif
    uint32_t chunks = (blocks ? blocks : 0x10000u) * (SCREEN_BLOCK_BYTES / MOVEM_CHUNK_BYTES);
#ifdef __m68k__
    /* the 68000: the original's movem pair, which C cannot express (ten longs one move at a time are 1.8 times it) */
    for (; chunks; chunks--, dst += MOVEM_CHUNK_BYTES)
        __asm__ volatile("movem.l (%0)+,%%d0-%%d7/%%a2-%%a3\n\tmovem.l %%d0-%%d7/%%a2-%%a3,(%1)"
                         : "+a"(src) : "a"(dst)
                         : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "a2", "a3", "memory");
#else
    /* elsewhere: portable C, the same order of reads and writes */
    _Static_assert(MOVEM_CHUNK_BYTES == 10 * sizeof(screen_long), "a chunk is ten longs");
    const screen_long *from = (const screen_long *)src;
    screen_long *to = (screen_long *)dst;
    for (; chunks; chunks--, from += 10, to += 10) {
        uint32_t l0 = from[0], l1 = from[1], l2 = from[2], l3 = from[3], l4 = from[4];
        uint32_t l5 = from[5], l6 = from[6], l7 = from[7], l8 = from[8], l9 = from[9];
        to[0] = l0, to[1] = l1, to[2] = l2, to[3] = l3, to[4] = l4;
        to[5] = l5, to[6] = l6, to[7] = l7, to[8] = l8, to[9] = l9;
    }
#endif
}

/* $28620 (asm): one screen, 200 blocks of 160 bytes (it enters copy_160_byte_blocks' loop) */
void copy_32000_bytes(const uint8_t *src, uint8_t *dst)
{
    copy_160_byte_blocks(src, dst, SCREEN_ROWS);
}

/* $2868C (asm): the colour (0..15) of pixel (x, y) on the back screen: one bit from each plane word of its
 * 16-pixel group. The row and group offsets are summed in words (`asl.w`, `add.w`, `adda.w`), as the original's. */
uint32_t get_pixel(int16_t x, int16_t y)
{
    const uint8_t *group = screen_back + pixel_offset(y, group_bytes((uint16_t)x));
    uint16_t bit = (uint16_t)(PIXEL_GROUP - 1 - (x & (PIXEL_GROUP - 1)));
    uint32_t colour = 0;
    for (uint32_t plane = 0; plane < PLANES; plane++)
        if (be16(group + 2 * plane) & (1u << bit))
            colour |= 1u << plane;
    return colour;
}

/* the sprite at `header` flipped left-right IN PLACE, its SPRITE_MIRRORED bit toggled: each row's groups in reverse
 * order, every plane word bit-reversed (two bit_reverse_table bytes, swapped), built in mirror_row_buffer and copied
 * back */
static void mirror_sprite(uint8_t *header)
{
    header[0] ^= SPRITE_MIRRORED;
    uint32_t groups = header[0] & SPRITE_GROUPS_MASK, rows = header[1];
    uint32_t row_bytes = groups * GROUP_BYTES;
    uint8_t *row = header + 2;
    for (uint32_t r = 0; r < rows; r++, row += row_bytes) {
        uint8_t *out = mirror_row_buffer;
        for (uint8_t *group = row + row_bytes; group > row; group -= GROUP_BYTES)
            for (uint8_t *word = group - GROUP_BYTES; word < group; word += 2) {
                *out++ = bit_reverse_table[word[1]];
                *out++ = bit_reverse_table[word[0]];
            }
        for (uint32_t at = 0; at < row_bytes; at++)
            row[at] = mirror_row_buffer[at];
    }
}

#ifndef __m68k__
/* four plane words onto the screen group at `at` through their transparency mask (where all four are 0) */
static void store_masked(uint8_t *at, const uint16_t planes[PLANES])
{
    uint16_t keep = (uint16_t)~(planes[0] | planes[1] | planes[2] | planes[3]);
    for (uint32_t plane = 0; plane < PLANES; plane++)
        wr16(at + 2 * plane, (uint16_t)((be16(at + 2 * plane) & keep) | planes[plane]));
}
#endif

#ifdef __m68k__
/* what blit_rows_68k reads, at fixed offsets (BLIT_ARG_*, which its asm names) */
struct blit_args {
    uint8_t *dst;
    const uint8_t *src;
    int16_t last_group, last_row, shift;
    uint16_t left, right;                       /* the masks, already merged for a one-group sprite */
    int16_t skip, opaque;                       /* sprite_source_skip; nonzero: the planes stored as they are */
    int16_t stride;                             /* SCREEN_STRIDE: the release build's next row */
};
#define BLIT_ARG_DST        0
#define BLIT_ARG_SRC        4
#define BLIT_ARG_LAST_GROUP 8
#define BLIT_ARG_LAST_ROW   10
#define BLIT_ARG_SHIFT      12
#define BLIT_ARG_LEFT       14
#define BLIT_ARG_RIGHT      16
#define BLIT_ARG_SKIP       18
#define BLIT_ARG_OPAQUE     20
#define BLIT_ARG_STRIDE     22
_Static_assert(offsetof(struct blit_args, dst) == BLIT_ARG_DST && offsetof(struct blit_args, src) == BLIT_ARG_SRC
               && offsetof(struct blit_args, last_group) == BLIT_ARG_LAST_GROUP
               && offsetof(struct blit_args, last_row) == BLIT_ARG_LAST_ROW && offsetof(struct blit_args, shift) == BLIT_ARG_SHIFT
               && offsetof(struct blit_args, left) == BLIT_ARG_LEFT && offsetof(struct blit_args, right) == BLIT_ARG_RIGHT
               && offsetof(struct blit_args, skip) == BLIT_ARG_SKIP && offsetof(struct blit_args, opaque) == BLIT_ARG_OPAQUE
               && offsetof(struct blit_args, stride) == BLIT_ARG_STRIDE,
               "blit_rows_68k's offsets");
#define BLIT_STR_(x) #x
#define BLIT_STR(x) BLIT_STR_(x)
#define BLIT_AT(field) BLIT_STR(BLIT_ARG_##field) "(%%a5)"
/* a0 to the next row: the original's lea in the pinned builds, the target's stride in the release build */
#ifndef FMP_PINNED
#define BLIT_NEXT_ROW "adda.w " BLIT_AT(STRIDE) ",%%a0\n\t"
#else
#define BLIT_NEXT_ROW "lea " BLIT_STR(SCREEN_ROW_BYTES) "(%%a0),%%a0\n\t"
#endif

/* one plane word of a shifted group: the source word under the mask d6 shifted, the previous group's carry (the low
 * word of `reg` before) ORed in; afterwards the plane in the low word and its own carry in the high. By lsl + swap for
 * a shift up to 6, by ror (16 - shift) above it: the same bits, in fewer cycles. */
#define BLIT_PLANE_LSL(reg) "move.w %%" reg ",%%d5\n\tmoveq #0,%%" reg "\n\tmove.w (%%a1)+,%%" reg "\n\tand.w %%d6,%%" reg \
                            "\n\tlsl.l %%d4,%%" reg "\n\tswap %%" reg "\n\tor.w %%d5,%%" reg "\n\t"
#define BLIT_PLANE_ROR(reg) "move.w %%" reg ",%%d5\n\tmoveq #0,%%" reg "\n\tmove.w (%%a1)+,%%" reg "\n\tand.w %%d6,%%" reg \
                            "\n\tror.l %%d4,%%" reg "\n\tor.w %%d5,%%" reg "\n\t"
/* d0-d3 onto the group at (a4)+ through their transparency mask (where all four are 0), the original's and/or pairs */
#define BLIT_STORE_MASKED(mask) "move.w %%d0,%%" mask "\n\tor.w %%d1,%%" mask "\n\tor.w %%d2,%%" mask "\n\tor.w %%d3,%%" mask \
                                "\n\tnot.w %%" mask "\n\tand.w %%" mask ",(%%a4)\n\tor.w %%d0,(%%a4)+\n\tand.w %%" mask \
                                ",(%%a4)\n\tor.w %%d1,(%%a4)+\n\tand.w %%" mask ",(%%a4)\n\tor.w %%d2,(%%a4)+\n\tand.w (%%a4),%%" \
                                mask "\n\tor.w %%d3,%%" mask "\n\tmove.w %%" mask ",(%%a4)+\n\t"
#define BLIT_STORE_OPAQUE "move.w %%d0,(%%a4)+\n\tmove.w %%d1,(%%a4)+\n\tmove.w %%d2,(%%a4)+\n\tmove.w %%d3,(%%a4)+\n\t"
/* a shifted row loop (label `row`): the carries cleared, each group's four planes (left mask first, right on the last
 * group, 0xffff between) stored by `store`, then the carry group masked; the row's skip; a6 counts the rows */
#define BLIT_SHIFTED(row, plane, store) \
    BLIT_STR(row) ":\n\tmove.w %%d6,%%a6\n\tmoveq #0,%%d0\n\tmoveq #0,%%d1\n\tmoveq #0,%%d2\n\tmoveq #0,%%d3\n\t" \
    "move.l %%a0,%%a4\n\tmove.w " BLIT_AT(LEFT) ",%%d6\n\tmove.w %%a2,%%d7\n" \
    BLIT_STR(row) "1:\n\ttst.w %%d7\n\tbne.s " BLIT_STR(row) "2f\n\tmove.w " BLIT_AT(RIGHT) ",%%d6\n" \
    BLIT_STR(row) "2:\n\t" plane("d0") plane("d1") plane("d2") plane("d3") store \
    "swap %%d0\n\tswap %%d1\n\tswap %%d2\n\tswap %%d3\n\tmoveq #-1,%%d6\n\tdbf %%d7," BLIT_STR(row) "1b\n\t" \
    BLIT_STORE_MASKED("d5") BLIT_NEXT_ROW "adda.w " BLIT_AT(SKIP) ",%%a1\n\t" \
    "move.w %%a6,%%d6\n\tdbf %%d6," BLIT_STR(row) "b\n\tbra.w 9f\n"

/* blit_sprite's rows on the 68000: the original's loops ($2832A on), which keep the four planes and their carries in
 * registers and mask the screen in place; GCC's code for the portable loop below took about four times its cycles
 * (STATUS.md "Speed on the ST"). It saves and restores d2-d7/a2-a6 itself; d0, d1, a0 and a1 are declared clobbers. */
static __attribute__((noinline)) void blit_rows_68k(const struct blit_args *args)
{
    __asm__ volatile(
        "movem.l %%d2-%%d7/%%a2-%%a6,-(%%sp)\n\t"
        "move.l %0,%%a5\n\t"
        "move.l " BLIT_AT(DST) ",%%a0\n\tmove.l " BLIT_AT(SRC) ",%%a1\n\t"
        "move.w " BLIT_AT(LAST_GROUP) ",%%a2\n\tmove.w " BLIT_AT(SHIFT) ",%%d4\n\tmove.w " BLIT_AT(LAST_ROW) ",%%d6\n\t"
        "tst.w " BLIT_AT(OPAQUE) "\n\tbne.w 5f\n\t"
        "tst.w %%d4\n\tbeq.w 4f\n\t"
        "cmp.w #6,%%d4\n\tbgt.w 3f\n"
        /* transparent, shifted by up to 6 */
        BLIT_SHIFTED(2, BLIT_PLANE_LSL, BLIT_STORE_MASKED("d5"))
        /* transparent, shifted by more: ror by (16 - shift) & 15 */
        "3:\n\tneg.w %%d4\n\tand.w #15,%%d4\n"
        BLIT_SHIFTED(7, BLIT_PLANE_ROR, BLIT_STORE_MASKED("d5"))
        /* transparent, unshifted: no carry group; the masks in a6 / a3, a row's count in d5 */
        "4:\n\tmove.w %%d6,%%d5\n\tmove.w " BLIT_AT(LEFT) ",%%a6\n\tmove.w " BLIT_AT(RIGHT) ",%%a3\n"
        "41:\n\tmove.w %%a2,%%d7\n\tmove.l %%a0,%%a4\n\tmove.w %%a6,%%d6\n"
        "42:\n\ttst.w %%d7\n\tbne.s 43f\n\tmove.w %%a3,%%d6\n"
        "43:\n\tmovem.w (%%a1)+,%%d0-%%d3\n\tand.w %%d6,%%d0\n\tand.w %%d6,%%d1\n\tand.w %%d6,%%d2\n\tand.w %%d6,%%d3\n\t"
        BLIT_STORE_MASKED("d4")
        "moveq #-1,%%d6\n\tdbf %%d7,42b\n\t"
        BLIT_NEXT_ROW "adda.w " BLIT_AT(SKIP) ",%%a1\n\tdbf %%d5,41b\n\tbra.w 9f\n"
        /* opaque */
        "5:\n\ttst.w %%d4\n\tbne.w 6f\n\t"
        /* opaque, unshifted: the groups copied as longs, masks ignored */
        "move.w " BLIT_AT(SKIP) ",%%d0\n"
        "51:\n\tmove.w %%a2,%%d7\n\tmove.l %%a0,%%a4\n"
        "52:\n\tmove.l (%%a1)+,(%%a4)+\n\tmove.l (%%a1)+,(%%a4)+\n\tdbf %%d7,52b\n\t"
        BLIT_NEXT_ROW "adda.w %%d0,%%a1\n\tdbf %%d6,51b\n\tbra.w 9f\n"
        /* opaque, shifted: the planes stored as they are, the carry group masked */
        "6:\n"
        BLIT_SHIFTED(8, BLIT_PLANE_LSL, BLIT_STORE_OPAQUE)
        "9:\n\tmovem.l (%%sp)+,%%d2-%%d7/%%a2-%%a6"
        : : "a"(args) : "d0", "d1", "a0", "a1", "cc", "memory");
}
#endif

/* the original's blitter (blit_sprite_clipped below, $2832A, its register entry): last_row + 1 rows of last_group + 1
 * groups from src to dst, the first group's planes ANDed with the left mask and the last's with the right, shifted
 * right by (16 - shift) & 15 pixels (the bits pushed out carried into the next group, which the row ends with).
 * Opaque stores the planes as they are (unshifted: all of them, masks ignored; shifted: all but the carry group).
 * With one group the masks merge -- into the globals, except on the unshifted transparent path. */
static void blit_sprite(uint8_t *dst, const uint8_t *src, int16_t shift, int16_t last_group, int16_t last_row, int opaque)
{
    uint16_t left = sprite_left_mask, right = sprite_right_mask;
    if (last_group == 0) {
        left = right = (uint16_t)(left & right);
        if (shift) {
            sprite_left_mask = left;
            sprite_right_mask = right;
        }
    }
#ifdef FMP_STE
    if (ste_blit_sprite(dst, src, shift, last_group, last_row, opaque, left, right, sprite_source_skip))
        return;                                  /* the release build on an STE */
#endif
#ifdef __m68k__
    const struct blit_args args = {dst, src, last_group, last_row, shift, left, right, sprite_source_skip, opaque != 0,
                                   (int16_t)SCREEN_STRIDE};
    blit_rows_68k(&args);
#else
    /* elsewhere: portable C, the same stores */
    for (int16_t row = 0; row <= last_row; row++, dst += SCREEN_STRIDE) {
        uint16_t carry[PLANES] = {0}, mask = left;
        uint8_t *at = dst;
        for (int16_t group = last_group; group >= 0; group--, at += GROUP_BYTES, mask = 0xffff) {
            if (opaque && !shift) {
                for (uint32_t byte = 0; byte < GROUP_BYTES; byte++)
                    at[byte] = *src++;
                continue;
            }
            if (group == 0)
                mask = right;
            uint16_t planes[PLANES];
            for (uint32_t plane = 0; plane < PLANES; plane++, src += 2) {
                uint32_t wide = (uint32_t)(be16(src) & mask) << shift;
                planes[plane] = shift ? (uint16_t)((wide >> 16) | carry[plane]) : (uint16_t)wide;
                carry[plane] = (uint16_t)wide;
            }
            if (opaque)
                for (uint32_t plane = 0; plane < PLANES; plane++)
                    wr16(at + 2 * plane, planes[plane]);
            else
                store_masked(at, planes);
        }
        if (shift)
            store_masked(at, carry);
        src += sprite_source_skip;
    }
#endif
}

/* $2832A (glue: a0 dst, a1 src, a2 last group, a3 last row, d4 the shift, d5 bit 14 opaque): blit_sprite by its
 * registers */
void blit_sprite_clipped(uint8_t *dst, const uint8_t *src, int16_t last_group, int16_t last_row, int16_t shift,
                         uint32_t flags)
{
    blit_sprite(dst, src, shift, last_group, last_row, flags & SPRITE_OPAQUE);
}

/* a - b in words as `sub.w` computes it: the true difference, whose sign `ble` / `bge` test (N ^ V); the callers keep
 * only its low word (word_of) for what follows */
static int32_t word_difference(int32_t a, int32_t b)
{
    return (int32_t)(int16_t)a - (int32_t)(int16_t)b;
}

static int16_t word_of(int32_t value)
{
    return (int16_t)value;
}


/* draw_sprite / draw_sprite_bottom: the sprite clipped to the window -- rows clip_y_min .. clip_y_max - 1, columns from
 * clip_x_min through clip_x_max (a sprite starting at clip_x_max is refused) -- whole rows off the top and bottom,
 * whole groups off the sides plus sprite_left/right_mask for the partial ones; mirrored in place first when its
 * SPRITE_MIRRORED bit disagrees with the index's sign, then blitted. The arithmetic is in words, as the original's,
 * and each test branches on the true sign of its subtraction (word_difference). */
static void draw_sprite_at(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank, int bottom)
{
    uint8_t *dst = screen + group_offset(x);
    int16_t shift = (int16_t)(-x & (PIXEL_GROUP - 1));
    uint8_t *header = bank_entry(bank, index);
    int16_t groups = header[0] & SPRITE_GROUPS_MASK, width = (int16_t)(groups << 4), rows = header[1];
    const uint8_t *src = header + 2;
    if (bottom)
        y = (int16_t)(y - rows + 1);
    int32_t room = word_difference(clip_y_max, y);
    if (room <= 0)
        return;
    if (word_of(room) < rows)
        rows = word_of(room);
    int32_t above = word_difference(y, clip_y_min);
    if (above < 0) {
        int16_t skipped = (int16_t)-word_of(above);
        int32_t left = word_difference(rows, skipped);
        if (left <= 0)
            return;
        rows = word_of(left);
        src += (uint32_t)((uint16_t)width >> 1) * (uint16_t)skipped;
        y = clip_y_min;
    }
    dst += screen_row_offset(y);
    sprite_source_skip = 0;
    sprite_clip_spare = 0;
    sprite_left_mask = 0xffff;
    sprite_right_mask = 0xffff;
    int32_t difference = word_difference(clip_x_min, x);
    int16_t cut = word_of(difference);
    if (difference > 0) {
        sprite_left_mask = left_clip_masks[cut & (PIXEL_GROUP - 1)];
        uint16_t skip = group_bytes((uint16_t)cut);
        sprite_source_skip = (int16_t)skip;
        src += (int16_t)skip;
        dst += (int16_t)skip;
        difference = word_difference(groups, skip >> 3);
        if (difference <= 0)
            return;
        groups = word_of(difference);
    }
    if (x >= clip_x_max)
        return;
    difference = word_difference((int16_t)(x + width - 1), clip_x_max);
    cut = word_of(difference);
    if (difference > 0) {
        sprite_right_mask = right_clip_masks[cut & (PIXEL_GROUP - 1)];
        uint16_t skip = group_bytes((uint16_t)cut);
        sprite_source_skip = (int16_t)((uint16_t)sprite_source_skip + skip);
        difference = word_difference(groups, skip >> 3);
        if (difference <= 0)
            return;
        groups = word_of(difference);
    }
    if (--groups < 0 || --rows < 0)
        return;
    if (((int16_t)(int8_t)header[0] ^ index) < 0)
        mirror_sprite(header);
    blit_sprite(dst, src, shift, groups, rows, index & SPRITE_OPAQUE);
}

/* $2810C (asm): the sprite with its top-left corner at (x, y) */
void draw_sprite(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank)
{
    draw_sprite_at(index, x, y, screen, bank, 0);
}

/* $28156 (asm): the same with y its bottom row */
void draw_sprite_bottom(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank)
{
    draw_sprite_at(index, x, y, screen, bank, 1);
}

/* the screen's two plane pairs at `at` under `mask`: kept where it is clear, the colour's where it is set */
static void fill_group(uint8_t *at, uint32_t mask, uint32_t planes01, uint32_t planes23)
{
    wr32(at, (be32(at) & ~mask) | (planes01 & mask));
    wr32(at + PLANE_PAIR_BYTES, (be32(at + PLANE_PAIR_BYTES) & ~mask) | (planes23 & mask));
}

/* columns x0..x1 (already clipped, x1 > x0) of `rows` rows from y: the first and last groups masked, the ones between
 * stored whole. (The original reaches those through a `bra.s` into an unrolled run, its displacement byte rewritten
 * for the span; a span past 19 groups -- a window wider than the screen -- would branch past the run, which the C
 * assumes none does.) The row offset is `mulu` then `adda.w`: a word, sign-extended. */
static void fill_spans(int16_t x0, int16_t y, int16_t x1, uint16_t rows, int16_t colour)
{
    uint8_t *row = screen_back + screen_row_offset(y) + (int16_t)group_bytes((uint16_t)x0);
    int16_t span = (int16_t)(((uint16_t)x1 >> 4) - ((uint16_t)x0 >> 4));
    uint32_t left = fill_left_masks[x0 & (PIXEL_GROUP - 1)], right = fill_right_masks[x1 & (PIXEL_GROUP - 1)];
    /* the colour's planes: (colour << 3) a word offset into the 8-byte entries, as the original's `lsl.w; adda.w` */
    const uint32_t *planes = (const uint32_t *)((const uint8_t *)fill_colour_planes
                                                + (int16_t)(uint16_t)((uint16_t)colour << FILL_COLOUR_SHIFT));
    uint32_t planes01 = planes[0], planes23 = planes[1];
    if (!span)
        left &= right;                                  /* one group: both masks on it */
    for (; rows; rows--, row += SCREEN_STRIDE) {
        fill_group(row, left, planes01, planes23);
        if (!span)
            continue;
        uint8_t *at = row + GROUP_BYTES;
        for (int16_t middle = 1; middle < span; middle++, at += GROUP_BYTES)
            fill_group(at, 0xffffffffu, planes01, planes23);
        fill_group(at, right, planes01, planes23);
    }
}

/* $286DC (asm): columns x0..x1 of rows y0..y1, both ends included, clipped to the window (clip_x_min .. clip_x_max,
 * clip_y_min .. clip_y_max) and refused when that leaves x1 <= x0 or y1 <= y0 */
void fill_rect(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour)
{
    if (x0 < clip_x_min)
        x0 = clip_x_min;
    if (x1 > clip_x_max)
        x1 = clip_x_max;
    if (y0 < clip_y_min)
        y0 = clip_y_min;
    if (y1 > clip_y_max)
        y1 = clip_y_max;
    if (x1 <= x0 || y1 <= y0)
        return;
    fill_spans(x0, y0, x1, (uint16_t)((uint16_t)(y1 - y0) + 1u), colour);
}

/* $27E96 (asm): columns x0..x1 of row y, the columns clipped as fill_rect's (refused when x1 <= x0) but the row
 * CLAMPED into the window, never refused */
void draw_hline(int16_t x0, int16_t y, int16_t x1, int16_t colour)
{
    if (x0 < clip_x_min)
        x0 = clip_x_min;
    if (x1 > clip_x_max)
        x1 = clip_x_max;
    if (y < clip_y_min)
        y = clip_y_min;
    if (y > clip_y_max)
        y = clip_y_max;
    if (x1 <= x0)
        return;
    fill_spans(x0, y, x1, 1, colour);
}

/* $2896A: the horizontal clip, as set_clip_y */
void set_clip_x(int16_t x_min, int16_t x_max)
{
    clip_x_min = x_min;
    clip_x_max = x_max;
}

/* where (x, y) lies outside the clip window, an OUT_* set (both edges inclusive) */
static int16_t outcode(int16_t x, int16_t y)
{
    int16_t code = 0;
    if (x < clip_x_min)
        code = OUT_LEFT;
    if (x > clip_x_max)
        code |= OUT_RIGHT;
    if (y < clip_y_min)
        code |= OUT_ABOVE;
    if (y > clip_y_max)
        code |= OUT_BELOW;
    return code;
}

/* divs.w: the quotient's word; on overflow the register is left as it was, so the dividend's low word */
static int16_t divs_word(int32_t dividend, int16_t divisor)
{
    int32_t quotient = dividend / divisor;
    return (int16_t)(quotient < INT16_MIN || quotient > INT16_MAX ? dividend : quotient);
}

/* one pixel, bit `bit` of the byte at `at` in each plane, set where the colour has the plane's bit and cleared where
 * not (the original's bset / bclr per plane, copied from its patch table: that table is exactly the colour's bits) */
static void plot_line_pixel(int16_t colour, uint8_t *at, int16_t bit)
{
    for (int plane = 0; plane < PLANES; plane++) {
        uint8_t *byte = at + 2 * plane;
        if ((colour >> plane) & 1)
            *byte |= (uint8_t)(1u << bit);
        else
            *byte &= (uint8_t)~(1u << bit);
    }
}

/* one pixel to the right: the bit index down, past 0 to the next byte (odd byte, then the next group's even) */
static void line_step_right(int16_t *bit, int16_t *byte_step, uint8_t **at)
{
    if (--*bit < 0) {
        *bit = BYTE_TOP_BIT;
        *byte_step ^= TO_ODD_BYTE ^ TO_NEXT_GROUP;
        *at += *byte_step;
    }
}

/* $27B04 (asm): Cohen-Sutherland against the clip window -- the outside point moved to the edge of its highest
 * outcode bit, by muls/divs.w, until both are in (or both share a side: nothing drawn) -- then Bresenham, left to
 * right. (The original copies the colour's four plane ops over the plotting code of the loop it runs; the C plots by
 * the colour's bits.) Arithmetic is the original's words throughout. */
void draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour)
{
    int16_t out0 = outcode(x0, y0), out1 = outcode(x1, y1);
    while (out0 | out1) {
        if (out0 & out1)
            return;
        int16_t out = out0 ? out0 : out1, dx = (int16_t)(x1 - x0), dy = (int16_t)(y1 - y0), x, y;
        if (out & (OUT_ABOVE | OUT_BELOW)) {
            y = out & OUT_BELOW ? clip_y_max : clip_y_min;
            x = (int16_t)(x0 + divs_word((int32_t)(int16_t)(y - y0) * dx, dy));
        } else {
            x = out & OUT_RIGHT ? clip_x_max : clip_x_min;
            y = (int16_t)(y0 + divs_word((int32_t)(int16_t)(x - x0) * dy, dx));
        }
        if (out0) {
            x0 = x, y0 = y, out0 = outcode(x, y);
        } else {
            x1 = x, y1 = y, out1 = outcode(x, y);
        }
    }
    colour &= COLOUR_MASK;
    int16_t dx = (int16_t)(x1 - x0);
    if (dx < 0) {
        int16_t swap_x = x0, swap_y = y0;
        dx = (int16_t)-dx, x0 = x1, y0 = y1, x1 = swap_x, y1 = swap_y;
    }
    int16_t dy = (int16_t)(y1 - y0), row_step = (int16_t)SCREEN_STRIDE;
    if (dy < 0)
        dy = (int16_t)-dy, row_step = (int16_t)-row_step;
    uint8_t *at = screen_back + pixel_offset(y0, group_bytes((uint16_t)x0));
    int16_t bit = (int16_t)(BYTE_TOP_BIT - (x0 & BYTE_TOP_BIT)), byte_step = TO_NEXT_GROUP;
    if (x0 & PIXELS_PER_BYTE)
        byte_step = TO_ODD_BYTE, at++;
    int steep = dy >= dx;
    int16_t error = (int16_t)((uint16_t)(steep ? dx : dy) >> 1);
    plot_line_pixel(colour, at, bit);
    for (uint16_t steps = (uint16_t)(steep ? dy : dx); steps; steps--) {
        if (steep) {
            at += row_step;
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
                at += row_step;
            }
        }
        plot_line_pixel(colour, at, bit);
    }
}

/* $27A88: the outline -- top and bottom by draw_hline (x0..x1), the sides by draw_line (y0..y1) */
void draw_rect(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour)
{
    draw_hline(x0, y0, x1, colour);
    draw_hline(x0, y1, x1, colour);
    draw_line(x0, y0, x0, y1, colour);
    draw_line(x1, y0, x1, y1, colour);
}

/* the fast path's test: `width` columns from x, group-aligned, and TILE_ROWS rows from y, all inside the window */
static int tile_fits(int16_t x, int16_t y, int16_t width)
{
    return x >= clip_x_min && (int16_t)(x + width - 1) <= clip_x_max && !(x & (PIXEL_GROUP - 1)) && y >= clip_y_min
           && (int16_t)(y + TILE_ROWS - 1) <= clip_y_max;
}

/* the screen byte of a tile's top left */
static uint8_t *tile_target(int16_t x, int16_t y, uint8_t *screen)
{
    return screen + group_offset(x) + screen_row_offset(y);
}


/* $16062 (asm): a 32x32 tile, its rows 0-7 and 24-31 masked (tile32_top/bottom_masks, a long per group) and the middle
 * stored whole, when tile_fits; otherwise the generic sprite routine, through the DATA jump vector */
void draw_tile32_aligned(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank)
{
    if (!tile_fits(x, y, 2 * PIXEL_GROUP)) {
        draw_sprite(index, x, y, screen, bank);
        return;
    }
    draw_tile32_rows(bank_entry(bank, index) + TILE_HEADER_BYTES, tile_target(x, y, screen), SCREEN_STRIDE);
}

/* draw_tile32_aligned's stores: the tile at `source` (its 32 rows of two groups) over `target`, rows `row_bytes`
 * apart (the screen's 160, or the release build's terrain buffer's, include/map_buffer.h) */
void draw_tile32_rows(const uint8_t *source, uint8_t *target, uint16_t row_bytes)
{
#ifdef __m68k__
    /* the 68000: the original's loops -- a masked row as a movem of its four longs and the screen ANDed in place, the
     * middle rows moved whole -- which GCC's code for the loop below took 2.15 times the cycles of */
    _Static_assert(TILE_ROWS == 4 * TILE32_MASKED_ROWS && 2 * GROUP_BYTES == 16, "8 masked, 16 whole, 8 masked rows of 16 bytes");
    const uint32_t *top = &tile32_top_masks[0][0], *bottom = &tile32_bottom_masks[0][0];
    __asm__ volatile(
        "moveq #7,%%d5\n"
        "1:\n\tmovem.l (%0)+,%%d0-%%d3\n\t"
        "move.l (%2)+,%%d4\n\tand.l %%d4,(%1)\n\tor.l %%d0,(%1)+\n\tand.l (%1),%%d4\n\tor.l %%d4,%%d1\n\tmove.l %%d1,(%1)+\n\t"
        "move.l (%2)+,%%d4\n\tand.l %%d4,(%1)\n\tor.l %%d2,(%1)+\n\tand.l (%1),%%d4\n\tor.l %%d4,%%d3\n\tmove.l %%d3,(%1)+\n\t"
        "adda.l %4,%1\n\tdbf %%d5,1b\n\t"
        "moveq #15,%%d5\n"
        "2:\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\t"
        "adda.l %4,%1\n\tdbf %%d5,2b\n\t"
        "moveq #7,%%d5\n"
        "3:\n\tmovem.l (%0)+,%%d0-%%d3\n\t"
        "move.l (%3)+,%%d4\n\tand.l %%d4,(%1)\n\tor.l %%d0,(%1)+\n\tand.l (%1),%%d4\n\tor.l %%d4,%%d1\n\tmove.l %%d1,(%1)+\n\t"
        "move.l (%3)+,%%d4\n\tand.l %%d4,(%1)\n\tor.l %%d2,(%1)+\n\tand.l (%1),%%d4\n\tor.l %%d4,%%d3\n\tmove.l %%d3,(%1)+\n\t"
        "adda.l %4,%1\n\tdbf %%d5,3b"
        : "+a"(source), "+a"(target), "+a"(top), "+a"(bottom)
        : "d"((uint32_t)row_bytes - 2 * GROUP_BYTES)   /* adda.l Dn: lea d16(An)'s 8 cycles */
        : "d0", "d1", "d2", "d3", "d4", "d5", "cc", "memory");
#else
    /* elsewhere: portable C, the same stores */
    for (int row = 0; row < TILE_ROWS; row++, source += 2 * GROUP_BYTES, target += row_bytes) {
        const uint32_t *masks = row < TILE32_MASKED_ROWS ? tile32_top_masks[row]
                                : row >= TILE_ROWS - TILE32_MASKED_ROWS ? tile32_bottom_masks[row - (TILE_ROWS - TILE32_MASKED_ROWS)]
                                                                         : 0;
        for (uint32_t group = 0; group < 2; group++)
            tile_group(target + GROUP_BYTES * group, source + GROUP_BYTES * group, masks ? masks[group] : 0);
    }
#endif
}

/* $16138 (asm): its 16-px twin, every row masked (tile16_masks) */
void draw_tile16_aligned(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank)
{
    if (!tile_fits(x, y, PIXEL_GROUP)) {
        draw_sprite(index, x, y, screen, bank);
        return;
    }
    const uint8_t *source = bank_entry(bank, index) + TILE_HEADER_BYTES;
    uint8_t *target = tile_target(x, y, screen);
    for (uint32_t row = 0; row < TILE_ROWS; row++, source += GROUP_BYTES, target += SCREEN_STRIDE)
        tile_group(target, source, tile16_masks[row]);
}
