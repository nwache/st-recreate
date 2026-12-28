/* The STE extras' start-up (src/ste.c ste_detect, ste_buffer; their buffers' ste_sound_alloc, ste_blit_alloc) and
 * ste_blit_sprite, cut out by atari/release/test_fixes_host.py, on a stub TOS.
 *
 *   SYSTEM BLITTER FREE: read_system_sv's answer, whether XBIOS Blitmode reports a blitter, and the largest free block's
 *   bytes. Prints what is present, the times the mixer was set, the blocks taken (their bytes), and who draws a sprite. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "tos.h"
#include "ste.h"

#define XBIOS_BLITMODE      64
#define BLITTER_FITTED      2
#define ARENA_BYTES         32768
#define ALL_BITS            0xffff
#define SHIFT               4
#define SPRITE_GROUPS       4                    /* 4 x 32 words: large enough for the blitter */
#define SPRITE_ROWS         32

uint8_t ste_present;
volatile uint8_t ste_enabled;
int32_t read_system_sv(void);
int32_t sprite_sv(void);
static int32_t system_found, blitter, largest;
static int mixer_set, sprites_blitted, blocks;
static uint32_t block_bytes[4], taken;
static uint8_t arena[ARENA_BYTES] __attribute__((aligned(8)));

int32_t read_system_sv(void) { return system_found; }
int32_t ste_sound_init_sv(void) { return ++mixer_set; }
int32_t sprite_sv(void) { return ++sprites_blitted; }
int ste_blitter_free(void) { return ste_enabled & STE_BLITTER; }
int32_t gemdos_malloc_largest(void) { return tos_malloc(MALLOC_LARGEST_FREE); }

int32_t fmp_xbios(const uint16_t *frame, uint32_t words)
{
    (void)words;
    if (frame[0] == XBIOS_BLITMODE)
        return blitter ? BLITTER_FITTED : 0;
    if (frame[0] != XBIOS_SUPEXEC)
        abort();
    return ((int32_t (*)(void))(uintptr_t)((uint32_t)frame[1] << 16 | frame[2]))();     /* linked without PIE: below 4 GB */
}

int32_t fmp_gemdos(const uint16_t *frame, uint32_t words)
{
    (void)words;
    uint32_t bytes = (uint32_t)frame[1] << 16 | frame[2];
    if (frame[0] != GEMDOS_MALLOC)
        abort();
    if (bytes == MALLOC_LARGEST_FREE)
        return largest;
    if (taken + bytes > ARENA_BYTES || blocks == 4)
        abort();
    uint8_t *block = arena + taken;
    taken += bytes;
    largest -= (int32_t)bytes;
    block_bytes[blocks++] = bytes;
    return (int32_t)(uintptr_t)block;
}

int main(int argc, char **argv)
{
    static uint8_t source[2], screen[2] __attribute__((aligned(2)));
    if (argc != 4)
        return 2;
    system_found = atoi(argv[1]), blitter = atoi(argv[2]), largest = atoi(argv[3]);
    ste_detect();
    int drawn = ste_blit_sprite(screen, source, SHIFT, SPRITE_GROUPS - 1, SPRITE_ROWS - 1, 0, ALL_BITS, ALL_BITS, 0);
    if (drawn != sprites_blitted)
        return 1;
    printf("present %d enabled %d mixer %d blocks", ste_present, ste_enabled, mixer_set);
    for (int block = 0; block < blocks; block++)
        printf(" %u", block_bytes[block]);
    printf(" sprite by the %s\n", drawn ? "blitter" : "68000");
    return 0;
}
