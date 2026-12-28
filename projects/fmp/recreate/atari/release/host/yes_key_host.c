/* The quit question's Y (src/desktop.c yes_key), cut out by atari/release/test_fixes_host.py, on a stub Keytbl.
 *
 *   Y_AT REMAP KEY: a keyboard whose key Y_AT types a y, the game's scancode swap on (REMAP 1) or off, and KEY as
 *   last_key holds it. Prints "yes" or "no". */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tos.h"

#define SCANCODES 128
#define SWAPPED_A 0x2c                           /* the pair of the game's table this test uses */
#define SWAPPED_B 0x11

volatile uint8_t keyboard_remap;
uint8_t scancode_remap_table[SCANCODES];
int yes_key(uint8_t key);

static uint8_t unshifted[SCANCODES];
static const uint8_t *tables[3] = {unshifted, 0, 0};

int32_t host_keytbl(uint32_t plain, uint32_t shifted, uint32_t capslock)
{
    (void)plain; (void)shifted; (void)capslock;
    return (int32_t)(uintptr_t)tables;           /* linked without PIE: below 4 GB */
}

int main(int argc, char **argv)
{
    if (argc != 4)
        return 2;
    memset(unshifted, 'x', sizeof unshifted);
    unshifted[atoi(argv[1])] = 'y';
    for (int code = 0; code < SCANCODES; code++)
        scancode_remap_table[code] = (uint8_t)code;
    scancode_remap_table[SWAPPED_A] = SWAPPED_B, scancode_remap_table[SWAPPED_B] = SWAPPED_A;
    keyboard_remap = (uint8_t)atoi(argv[2]);
    puts(yes_key((uint8_t)atoi(argv[3])) ? "yes" : "no");
    return 0;
}
