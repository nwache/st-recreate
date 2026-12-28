/* The driver's scancode (src/ikbd.c) with its layout table, and the typed characters' table (src/files.c key_ascii), cut
 * out by atari/release/test_fixes_host.py.
 *
 *   REMAP CODE...: with the layout swap on (REMAP 1, a QWERTY keyboard) or off, what each key pressed types: the key_ascii
 *   character of the last_key it leaves, '.' for none. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "ikbd.h"
#include "text.h"

static const uint16_t no_arrows[] = {0};
const uint16_t *key_bit_table = no_arrows;
uint16_t keyboard_remap;
volatile uint8_t last_key, arrow_key_bits;
uint8_t press(uint8_t code);

int main(int argc, char **argv)
{
    keyboard_remap = (uint16_t)atoi(argv[1]);
    for (int n = 2; n < argc; n++) {
        press((uint8_t)atoi(argv[n]));
        putchar(key_ascii[last_key] ? key_ascii[last_key] : '.');
    }
    putchar('\n');
    return 0;
}
