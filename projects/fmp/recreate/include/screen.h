/* The screen module's C side (src/screen.c): the random number generator. */
#ifndef FMP_SCREEN_H
#define FMP_SCREEN_H

#include <stdint.h>

#include "fmp.h"

#define RANDOM_HIGH         FMP_ADDR(0x2a15au)   /* word: the generator's high half, and its result */
#define RANDOM_LOW          FMP_ADDR(0x2a15cu)   /* word: the low half, whose bits 13 and 14 feed it */
#define RANDOM_SHIFTS       16                   /* one call shifts the 32-bit register a whole word */
#define RANDOM_TAP_BIT      14                   /* of (low << 1) ^ low: bit 13 ^ bit 14 of the low half */

uint32_t random16(uint8_t *image);                                                     /* $26548 */

#define PAK_SUFFIX          FMP_ADDR(0x2669cu)   /* ".PAK", in TEXT */
#define PAK_NAME_BYTES      20                   /* load_pak_resource's name buffer in its frame */
#define PAK_FILE_LONG       4                    /* the file's two header longs: packed, unpacked size */
#define PAK_SLACK           8                    /* the block's room past the unpacked bytes */
#define PAK_COUNT_BYTES     2                    /* the container: a word count, then a long offset per entry */
uint32_t load_pak_resource(uint8_t *image, uint32_t name, uint32_t entries_out);       /* $2657E */

/* swap_screens: `trap #5`, whose handler (install_swap_trap) flips the screens and waits for the next VBL */
#define V_BAS_AD            0x44eu               /* TOS system variable: the logical screen (absolute; image is 0 on target) */
#define FRCLOCK             0x466u               /* TOS system variable: the VBL count (long) */
#define VIDEO_BASE_REG      0xff8200u            /* long at the Shifter: bytes 1 and 3 are the video base's high and mid */
#define SWAP_WAIT_FLAG      FMP_ADDR(0x2a25cu)   /* word: the handler clears it (read nowhere in the ported code) */
#define SWAP_WAIT_POLLS     FMP_ADDR(0x2a25eu)   /* word: the handler's VBL-wait iterations */
#define SWAP_VBL_WAIT_PC    0x26ad2u             /* the handler's `cmp.l $466.w,d0`: its wait re-reads the clock here */
void swap_screens(uint8_t *image);                                                     /* $26A4A */
void swap_screens_trap5(uint8_t *image);                                               /* $26A7E (trap #5) */
#define SWAP_TRAP_VECTOR    0x25                 /* trap #5's exception vector number (Setexc) */
#define SWAP_TRAP_HANDLER   FMP_ADDR(0x26a7eu)   /* swap_screens_trap5, the handler (asm, supervisor) */
#define SAVED_TRAP5_VECTOR  FMP_ADDR(0x2a260u)   /* long: the vector install_swap_trap replaced */
void install_swap_trap(uint8_t *image);                                                /* $26A4E */
void remove_swap_trap(uint8_t *image);                                                 /* $26A68 */
#define SCREEN_BACK_BLOCK   FMP_ADDR(0x2bb4cu)   /* long: the back screen's Malloc block (unaligned) */
#define SCREEN_BACK_ALLOC   0x7e02               /* its size: a screen and the room to round it up to 256 */
#define SCREEN_ALIGN_SHIFT  8                    /* the back screen starts on the block's next 256-byte boundary */
#define CLIP_RIGHT_EDGE     319                  /* init_screens' clip box: the whole low-res screen */
#define CLIP_BOTTOM_EDGE    199
void init_screens(uint8_t *image);                                                     /* $264C6 */
void free_screens(uint8_t *image);                                                     /* $2652C */

#endif
