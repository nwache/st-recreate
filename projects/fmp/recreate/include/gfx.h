/* The drawing primitives (src/gfx.c): the clip window, screen copies, a pixel read, the sprite engine, the fills, the
 * line and the aligned tiles. Native (batch 137): the window, the sprite clip state and the tables are defined in
 * gfx.c, pinned (include/fmp_at.h). */
#ifndef FMP_GFX_H
#define FMP_GFX_H

#include <stdint.h>

#include "machine.h"
#include "fmp.h"

#define SCREEN_ROW_BYTES    160                  /* low resolution: 320 pixels x 4 planes */
#define SCREEN_BLOCK_BYTES  160                  /* copy_160_byte_blocks' unit: one low-resolution row */
#define SCREEN_ROWS         200
#define MOVEM_CHUNK_BYTES   40                   /* copy_160_byte_blocks: ten registers a movem */
#define PLANES              4                    /* bit-planes, interleaved by 16-pixel word */
#define PIXEL_GROUP         16                   /* pixels per plane word */
#define GROUP_BYTES         (PLANES * 2)         /* one 16-pixel group, four plane words */
#define COLOURS             16

/* THE DRAWING TARGET'S ROW STRIDE. The pinned builds draw on the original's 160-byte rows. The release build may draw
 * the board into a picture wider than the screen (the STE's hardware scroll, include/playfield.h): screen_stride is
 * the bytes between two rows of screen_back (160 unless such a picture is the target), and a row's offset is the
 * whole product, not its low word (a picture's rows pass 32 KB). The routines drawing on screen_back -- sprites,
 * fills, lines, pixels, tiles, glyphs and their clip rows -- take it; the screen copies, the cursor, the terrain
 * buffer and the blitter's window keep their own strides. */
#ifndef FMP_PINNED
extern uint16_t screen_stride;
#define SCREEN_STRIDE       screen_stride
#else
#define SCREEN_STRIDE       SCREEN_ROW_BYTES
#endif

/* row y's byte offset on the drawing target: the original's word product (mulu.w, its low word added by adda.w as a
 * signed word) in the pinned builds, the whole product in the release build */
static inline int32_t screen_row_offset(int16_t y)
{
#ifndef FMP_PINNED
    return (int32_t)y * (int16_t)screen_stride;  /* muls.w: a stride below 32 KB */
#else
    return (int16_t)(uint16_t)((uint16_t)y * SCREEN_ROW_BYTES);
#endif
}
#define COLOUR_MASK         0xf                  /* four planes' worth of colour */

/* ---- the window: rows clip_y_min .. clip_y_max - 1 for draw_sprite, both ends inclusive for the fills and lines ---- */
#define CLIP_RIGHT_EDGE     319                  /* the whole low-res screen: the original's initial box, init_screens' */
#define CLIP_BOTTOM_EDGE    199
extern int16_t clip_y_min, clip_y_max;           /* $2A6E0, $2A6E2 */
extern int16_t clip_x_min, clip_x_max;           /* $2A6E4, $2A6E6 */
extern int32_t clip_top_offset, clip_bottom_offset;   /* $27294, $27298 (TEXT): set_clip_rows' row byte offsets */
void nop_stub(void);                                                                   /* $289C2 */
void set_clip_y(int16_t y_min, int16_t y_max);                                         /* $28982 */
void set_clip_rows(int16_t top, int16_t bottom);                                       /* $2899A */
void set_clip_x(int16_t x_min, int16_t x_max);                                         /* $2896A */
void copy_160_byte_blocks(const uint8_t *src, uint8_t *dst, uint16_t blocks);          /* $28636 */
void copy_32000_bytes(const uint8_t *src, uint8_t *dst);                               /* $28620 */
uint32_t get_pixel(int16_t x, int16_t y);                                              /* $2868C */
extern const uint16_t pixel_bits[PIXEL_GROUP];   /* $28FBE: pixel n's bit in a plane word (board_setup.c) */
void plot_pixel(int16_t x, int16_t y, int16_t colour);                                 /* $18532 */

/* ---- the sprite engine (draw_sprite): a bank is a table of long offsets to sprites {byte groups | SPRITE_MIRRORED,
 * byte rows, rows x groups x 4 plane words}; the index picks the entry (scaled as a word, so it may be negative) ---- */
extern int16_t sprite_source_skip;               /* $2A6E8: source bytes skipped a row by the side clips */
extern uint16_t sprite_clip_spare;               /* $2A6EA: draw_sprite zeroes it, nothing reads it */
extern uint16_t sprite_left_mask;                /* $2A6EC: the first plane word's mask (a left clip) */
extern uint16_t sprite_right_mask;               /* $2A6EE: ...and the last's */
extern const uint16_t right_clip_masks[PIXEL_GROUP];   /* $2A6F0: keeping all but the last n pixels */
extern const uint16_t left_clip_masks[PIXEL_GROUP];    /* $2A710: ...all but the first n */
#define BYTE_VALUES         256
extern const uint8_t bit_reverse_table[BYTE_VALUES];   /* $2A730 */
#define MIRROR_ROW_BYTES    160                  /* mirror_row_buffer: up to a screen row, to the DATA's end at $2A8D0 */
/* (a sprite row may be 127 groups, 1016 bytes; the original would overflow into the BSS past it. The game mirrors
 * none wider than the screen; past 20 groups the relocatable build would overflow into what follows.) */
extern uint8_t mirror_row_buffer[MIRROR_ROW_BYTES];    /* $2A830: one sprite row, mirrored, before it is copied back */
#define SPRITE_MIRRORED     0x80                 /* in the groups byte: the data is stored mirrored */
#define SPRITE_GROUPS_MASK  0x7f
#define SPRITE_OPAQUE       0x4000               /* index bit: store the planes without the transparency mask */
#define SPRITE_INDEX_SCALE  4                    /* bytes per bank entry */
void draw_sprite(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank);                     /* $2810C */
void draw_sprite_bottom(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank);              /* $28156 */
void blit_sprite_clipped(uint8_t *dst, const uint8_t *src, int16_t last_group, int16_t last_row, int16_t shift,
                         uint32_t flags);                                              /* $2832A (glue) */

/* ---- fill_rect / draw_hline: the first and last groups masked, the ones between stored whole ---- */
extern const uint32_t fill_left_masks[PIXEL_GROUP];    /* $28820: by x & 15, the first group's (the word mask twice) */
extern const uint32_t fill_right_masks[PIXEL_GROUP];   /* $28860: ...the last group's (the pixel at x included) */
extern const uint32_t fill_colour_planes[COLOURS][PLANES / 2];   /* $288A0: each colour's four plane words */
#define FILL_COLOUR_SHIFT   3                    /* a colour's byte offset in fill_colour_planes: colour << 3 */
#define PLANE_PAIR_BYTES    4                    /* the fill stores two plane words at a time */
void fill_rect(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour);        /* $286DC */
void draw_hline(int16_t x0, int16_t y, int16_t x1, int16_t colour);                    /* $27E96 */

/* ---- draw_line ---- */
#define BYTE_TOP_BIT        7                    /* draw_line's pixel: bit 7 - (x & 7) of its byte */
#define PIXELS_PER_BYTE     8                    /* x & 8: the group's odd (second) byte */
#define TO_ODD_BYTE         1                    /* the byte steps going right: even -> odd, odd -> next group */
#define TO_NEXT_GROUP       7
#define OUT_LEFT            1                    /* draw_line's outcodes: outside the clip window, by side */
#define OUT_RIGHT           2
#define OUT_ABOVE           4
#define OUT_BELOW           8
void draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour);        /* $27B04 */
void draw_rect(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t colour);        /* $27A88 */

/* ---- the aligned tile blitters: tiles 32 rows high, 16 or 32 wide ---- */
#define TILE_ROWS           32
#define TILE_HEADER_BYTES   2                    /* skipped: the sprite header draw_sprite reads */
#define TILE32_MASKED_ROWS  8                    /* rows 0-7 and 24-31 masked, 8-23 stored whole */
extern const uint32_t tile32_top_masks[TILE32_MASKED_ROWS][2];      /* $1623C: per masked row, a long per group */
extern const uint32_t tile32_bottom_masks[TILE32_MASKED_ROWS][2];   /* $1627C */
extern const uint32_t tile16_masks[TILE_ROWS];   /* $1633C: one long per row, all 32 masked */
void draw_tile32_aligned(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank);            /* $16062 */
void draw_tile32_rows(const uint8_t *source, uint8_t *target, uint16_t row_bytes);   /* its stores, any row step */
/* entry `index` of a bank: the bank's long offset at index * 4 (a word, so a negative index reads below), from the
 * bank */
static inline uint8_t *bank_entry(uint8_t *bank, int16_t index)
{
    return bank + be32(bank + (int16_t)(index * SPRITE_INDEX_SCALE));
}

/* one 16-px group: the screen's bits under `keep` kept, the tile's ORed over them (the tile routines' portable C) */
static inline void tile_group(uint8_t *target, const uint8_t *source, uint32_t keep)
{
    for (uint32_t pair = 0; pair < GROUP_BYTES; pair += 4)
        wr32(target + pair, (be32(target + pair) & keep) | be32(source + pair));
}
void draw_tile16_aligned(int16_t index, int16_t x, int16_t y, uint8_t *screen, uint8_t *bank);            /* $16138 */

#endif
