/* The start's memory (src/game.c start_memory, allocate), cut out by atari/release/test_fixes_host.py, over a ROOM-byte
 * area in the place of the start's code.
 *
 *   ROOM SIZE...: each SIZE asked of allocate, before the menu is left (nothing handed out), then after start_memory_open.
 *   Prints, for each, the block's offset in the area, or "malloc SIZE"; then "again" and the first after another open. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "start_memory.h"

__asm__(".data\n.balign 16\n.globl fmp_start_only\nfmp_start_only: .zero " ROOM_TEXT "\n.globl fmp_start_only_end\nfmp_start_only_end:\n.text");
extern uint8_t fmp_start_only[];
uint8_t *allocate(uint32_t bytes);

static uint8_t heap[1];
int32_t gemdos_malloc(uint32_t size)
{
    printf(" malloc %u", (unsigned)size);
    return (int32_t)(uintptr_t)heap;             /* linked without PIE: below 4 GB */
}

static void ask(const char *size)
{
    uint8_t *block = allocate((uint32_t)atol(size));
    if (block != heap)
        printf(" %ld", (long)(block - fmp_start_only));
}

int main(int argc, char **argv)
{
    ask(argv[1]);
    printf(" open");
    start_memory_open();
    for (int n = 1; n < argc; n++)
        ask(argv[n]);
    printf(" again");
    start_memory_open();
    ask(argv[1]);
    printf("\n");
    return 0;
}
