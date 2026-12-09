/* The screen module's C side (src/screen.c): the random number generator, the .PAK loader, the two screens and their
 * swap. Native (batch 131): its globals are defined in screen.c, pinned (include/fmp_at.h). */
#ifndef FMP_SCREEN_H
#define FMP_SCREEN_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"

enum { RANDOM_HIGH, RANDOM_LOW, RANDOM_WORDS };  /* random_seed's halves: the high one is the result */
extern uint16_t random_seed[RANDOM_WORDS];       /* $2A15A */
#define RANDOM_SHIFTS       16                   /* one call shifts the 32-bit register a whole word */
#define RANDOM_TAP_BIT      14                   /* of (low << 1) ^ low: bit 13 ^ bit 14 of the low half */

uint32_t random16(void);                                                     /* $26548 */

#define PAK_NAME_BYTES      20                   /* load_pak_resource's name buffer in its frame */
#define PAK_FILE_LONG       4                    /* the file's two header longs: packed, unpacked size */
#define PAK_SLACK           8                    /* the block's room past the unpacked bytes */
#define PAK_COUNT_BYTES     2                    /* the container: a word count, then a long offset per entry */
#define PAK_ENTRY_BYTES     4                    /* a container entry: one long offset from the block */
uint8_t *load_pak_resource(const char *name, uint8_t **entries);                       /* $2657E */
/* ...for callers still on the image model: the name and the entry array as addresses, the block returned as one */
static inline uint32_t load_pak_resource_at(uint8_t *image, uint32_t name, uint32_t entries)
{
    return LEGACY_ADDRESS(load_pak_resource((const char *)(image + name), (uint8_t **)(image + entries)));
}

/* swap_screens: `trap #5`, whose handler (install_swap_trap) flips the screens and waits for the next VBL */
#define V_BAS_AD            0x44eu               /* TOS system variable: the logical screen (LOW_MEMORY) */
#define FRCLOCK             0x466u               /* TOS system variable: the VBL count (long) */
#define VIDEO_BASE_REG      0xff8200u            /* long at the Shifter: bytes 1 and 3 are the video base's high and mid */
#define VIDEO_BASE_HIGH     0x00ff0000u          /* the screen address's high byte, in place for byte 1 */
#define VIDEO_BASE_MID      0x000000ffu          /* ...its mid byte, once shifted down to byte 3 */
extern uint8_t *screen_front;                    /* $2AB48: the screen on display (SCREEN_FRONT_PTR) */
extern uint8_t *screen_back;                     /* $2AB70: the screen drawn on (SCREEN_BACK_PTR) */
extern uint8_t *pak_screen_buffer;               /* $2AB4C: where a full-screen picture is unpacked (PAK_SCREEN_BUFFER) */
extern uint16_t swap_wait_flag;                  /* $2A25C: the handler clears it (read nowhere in the ported code) */
extern uint16_t swap_wait_polls;                 /* $2A25E: the handler's VBL-wait iterations */
#define SWAP_VBL_WAIT_PC    0x26ad2u             /* the handler's `cmp.l $466.w,d0`: its wait re-reads the clock here */
void swap_screens(void);                                                               /* $26A4A */
void swap_screens_trap5(void);                                                         /* $26A7E (trap #5) */
#define SWAP_TRAP_VECTOR    0x25                 /* trap #5's exception vector number (Setexc) */
#define SWAP_TRAP_HANDLER   FMP_ADDR(0x26a7eu)   /* swap_screens_trap5's entry: the original's, its splice stub on target */
extern uint32_t saved_trap5_vector;              /* $2A260: the vector install_swap_trap replaced */
void install_swap_trap(void);                                                          /* $26A4E */
void remove_swap_trap(void);                                                           /* $26A68 */
extern uint8_t *screen_back_alloc;               /* $2BB4C: the back screen's Malloc block (unaligned) */
#define SCREEN_BACK_BYTES   0x7e02               /* its size: a screen and the room to round it up to 256 */
#define SCREEN_ALIGN_SHIFT  8                    /* the back screen starts on the block's next 256-byte boundary */
void init_screens(void);                                                               /* $264C6 */
void free_screens(void);                                                               /* $2652C */

#endif
