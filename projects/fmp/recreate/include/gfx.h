/* The drawing module's C side (src/gfx.c): the clip settings, screen copies, a pixel read. The line, rectangle
 * and character primitives are asm and stay the original's. */
#ifndef FMP_GFX_H
#define FMP_GFX_H

#include <stdint.h>

#include "fmp.h"

#define CLIP_Y_MIN          FMP_ADDR(0x2a6e0u)   /* the drawing window: rows CLIP_Y_MIN .. CLIP_Y_MAX - 1 (draw_sprite) */
#define CLIP_Y_MAX          FMP_ADDR(0x2a6e2u)
#define CLIP_TOP_OFFSET     FMP_ADDR(0x27294u)   /* long, in the TEXT segment: the top clip row's byte offset */
#define CLIP_BOTTOM_OFFSET  FMP_ADDR(0x27298u)
#define SCREEN_ROW_BYTES    160                  /* low resolution: 320 pixels x 4 planes */

#define SCREEN_BLOCK_BYTES  160                  /* copy_160_byte_blocks' unit: one low-resolution row */
#define SCREEN_ROWS         200
#define MOVEM_CHUNK_BYTES   40                   /* copy_160_byte_blocks: ten registers a movem */
#define SCREEN_BACK_PTR     FMP_ADDR(0x2ab70u)   /* pointer to the back screen */
#define PLANES              4                    /* bit-planes, interleaved by 16-pixel word */
#define PIXEL_GROUP         16                   /* pixels per plane word */

/* ---- the sprite engine (draw_sprite): a bank is a table of long offsets to sprites {byte groups | SPRITE_MIRRORED,
 * byte rows, rows x groups x 4 plane words}; the index picks the entry (scaled as a word, so it may be negative) ---- */
#define CLIP_X_MIN          FMP_ADDR(0x2a6e4u)
#define CLIP_X_MAX          FMP_ADDR(0x2a6e6u)
#define CLIP_RIGHT_EDGE     319                  /* the whole low-res screen: the original's initial box, init_screens' */
#define CLIP_BOTTOM_EDGE    199
extern int16_t clip_y_min, clip_y_max;           /* $2A6E0, $2A6E2: the same words as native data (gfx.c) */
extern int16_t clip_x_min, clip_x_max;           /* $2A6E4, $2A6E6 */
#define SPRITE_SOURCE_SKIP  FMP_ADDR(0x2a6e8u)   /* word: source bytes skipped a row by the side clips */
#define SPRITE_CLIP_SPARE   FMP_ADDR(0x2a6eau)   /* word: draw_sprite zeroes it, nothing reads it here */
#define SPRITE_LEFT_MASK    FMP_ADDR(0x2a6ecu)   /* word: the first plane word's mask (a left clip) */
#define SPRITE_RIGHT_MASK   FMP_ADDR(0x2a6eeu)   /* ...and the last's */
#define RIGHT_CLIP_MASKS    FMP_ADDR(0x2a6f0u)   /* 16 words: the mask keeping all but the last n pixels */
#define LEFT_CLIP_MASKS     FMP_ADDR(0x2a710u)   /* 16 words: ...all but the first n */
#define BIT_REVERSE_TABLE   FMP_ADDR(0x2a730u)   /* 256 bytes */
#define MIRROR_ROW_BUFFER   FMP_ADDR(0x2a830u)   /* one sprite row, mirrored, before it is copied back */
#define SPRITE_MIRRORED     0x80                 /* in the groups byte: the data is stored mirrored */
#define SPRITE_GROUPS_MASK  0x7f
#define SPRITE_OPAQUE       0x4000               /* index bit: store the planes without the transparency mask */
#define SPRITE_INDEX_SCALE  4                    /* bytes per bank entry */
#define GROUP_BYTES         (PLANES * 2)         /* one 16-pixel group, four plane words */
#define PIXEL_BITS          FMP_ADDR(0x28fbeu)   /* 16 words: pixel n's bit in a plane word (plot_pixel) */
#define COLOUR_MASK         0xf                  /* plot_pixel: four planes' worth of colour */

void draw_sprite(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank);  /* $2810C */
void blit_sprite_clipped(uint8_t *image, uint32_t dst, uint32_t src, int16_t last_group, int16_t last_row, int16_t shift,
                         uint32_t flags);                                             /* $2832A (glue) */
void draw_sprite_bottom(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen,
                        uint32_t bank);                                               /* $28156 */
void copy_160_byte_blocks(uint8_t *image, uint32_t src, uint32_t dst, uint16_t blocks);  /* $28636 */
void copy_32000_bytes(uint8_t *image, uint32_t src, uint32_t dst);                     /* $28620 */
uint32_t get_pixel(uint8_t *image, int16_t x, int16_t y);                              /* $2868C */
void nop_stub(uint8_t *image);                                                         /* $289C2 */
void set_clip_y(uint8_t *image, int16_t y_min, int16_t y_max);                         /* $28982 */
void set_clip_rows(uint8_t *image, int16_t top, int16_t bottom);                       /* $2899A */
void plot_pixel(uint8_t *image, int16_t x, int16_t y, int16_t colour);                 /* $18532 */

/* ---- fill_rect: an unrolled fill whose `bra.s` into the run of middle-group stores it rewrites per call ---- */
#define FILL_SPAN_DISPLACEMENTS FMP_ADDR(0x28760u) /* byte per group span 1..19: that branch's displacement */
#define FILL_SPAN_BRANCH    FMP_ADDR(0x287bdu)   /* the branch's displacement byte, in TEXT */
#define FILL_LEFT_MASKS     FMP_ADDR(0x28820u)   /* long per x & 15: the first group's mask, for both plane pairs */
#define FILL_RIGHT_MASKS    FMP_ADDR(0x28860u)   /* long per x & 15: the last group's (the pixel at x included) */
#define FILL_COLOUR_PLANES  FMP_ADDR(0x288a0u)   /* 8 bytes per colour: its four plane words */
#define FILL_COLOUR_SHIFT   3
#define FILL_MASK_BYTES     4                    /* a mask table entry: the word mask twice */
#define PLANE_PAIR_BYTES    4                    /* the fill stores two plane words at a time */
#define HLINE_SPAN_DISPLACEMENTS FMP_ADDR(0x27f12u) /* draw_hline's own copies of the four, and its own bra.s */
#define HLINE_SPAN_BRANCH   FMP_ADDR(0x27f6du)
#define HLINE_LEFT_MASKS    FMP_ADDR(0x27fc8u)
#define HLINE_RIGHT_MASKS   FMP_ADDR(0x28008u)
#define HLINE_COLOUR_PLANES FMP_ADDR(0x28048u)
void fill_rect(uint8_t *image, int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour);   /* $286DC */
void draw_hline(uint8_t *image, int16_t x0, int16_t y, int16_t x1, int16_t colour);    /* $27E96 */
#define LINE_PLOT_PATCHES   FMP_ADDR(0x27d98u)   /* per colour: bset/bclr d1,n(a6) for the four planes, and a nop */
#define LINE_PATCH_STRIDE   16
#define LINE_PATCH_BYTES    14                   /* the four instructions, copied over the plotting loop's */
#define LINE_PLOT_UP_STEEP  FMP_ADDR(0x27cc8u)   /* the plotting code of draw_line's four loops */
#define LINE_PLOT_DOWN_STEEP FMP_ADDR(0x27d04u)
#define LINE_PLOT_UP_FLAT   FMP_ADDR(0x27d46u)
#define LINE_PLOT_DOWN_FLAT FMP_ADDR(0x27d80u)
#define BYTE_TOP_BIT        7                    /* draw_line's pixel: bit 7 - (x & 7) of its byte */
#define PIXELS_PER_BYTE     8                    /* x & 8: the group's odd (second) byte */
#define TO_ODD_BYTE         1                    /* the byte steps going right: even -> odd, odd -> next group */
#define TO_NEXT_GROUP       7
#define BSET_BIT            0x40                 /* in an op's low opcode byte: bset (11) rather than bclr (10) */
#define OUT_LEFT            1                    /* draw_line's outcodes: outside the clip window, by side */
#define OUT_RIGHT           2
#define OUT_ABOVE           4
#define OUT_BELOW           8
void draw_line(uint8_t *image, int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour);   /* $27B04 */
void draw_rect(uint8_t *image, int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour);   /* $27A88 */
#define TILE_ROWS           32                   /* the aligned tile blitters: tiles 32 rows high, 16 or 32 wide */
#define TILE_HEADER_BYTES   2                    /* skipped: the sprite header draw_sprite reads */
#define TILE32_TOP_MASKS    FMP_ADDR(0x1623cu)   /* per masked row, a long per 16-px group: the screen bits kept */
#define TILE32_BOTTOM_MASKS FMP_ADDR(0x1627cu)
#define TILE32_MASKED_ROWS  8                    /* rows 0-7 and 24-31 masked, 8-23 stored whole */
#define TILE16_MASKS        FMP_ADDR(0x1633cu)   /* one long per row, all 32 masked */
void draw_tile32_aligned(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank);   /* $16062 */
void draw_tile16_aligned(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t screen, uint32_t bank);   /* $16138 */
void set_clip_x(uint8_t *image, int16_t x_min, int16_t x_max);                         /* $2896A */

/* a sprite on the back screen, from the bank `bank_ptr` points at (draw_sprite with the usual screen) */
static inline void draw_back_sprite(uint8_t *image, int16_t index, int16_t x, int16_t y, uint32_t bank_ptr)
{
    draw_sprite(image, index, x, y, be32(image + SCREEN_BACK_PTR), be32(image + bank_ptr));
}

#endif
