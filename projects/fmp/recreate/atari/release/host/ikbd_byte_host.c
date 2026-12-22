/* ikbd_read_byte and scancode (src/ikbd.c), cut out by atari/release/test_fixes_host.py, against a stub ACIA: its
 * status says a byte is waiting (IRQ, RX full, no overrun) and its data port hands out the bytes of `incoming` one a
 * read. Each byte the interrupt takes is one ikbd_read_byte.
 *
 * Prints "<what>: data reads N, last_key K, arrows A": the up arrow (a key of the arrow table) pressed then released,
 * each one byte, then the A key pressed. The release takes each byte in its own interrupt (A arrives: last_key 30);
 * the original read the port a second time after the arrow's release (bug 18) -- its complement of the arrow's bit
 * has bit 5, the overrun bit, set -- so it took A's byte there and lost it (last_key stays 0). */
#include <stdint.h>
#include <stdio.h>
#include "machine.h"
#include "hw.h"
#include "ikbd.h"

#define UP_ARROW    0x48
#define KEY_A       0x1e
#define UP_BIT      0x01

static const uint16_t arrows[] = {UP_BIT << 8 | UP_ARROW, 0};
static const uint8_t incoming[] = {UP_ARROW, UP_ARROW | SCANCODE_RELEASE, KEY_A};
static int next_byte, data_reads;

const uint16_t *key_bit_table = arrows;
uint16_t keyboard_remap;
const uint8_t scancode_remap_table[SCANCODES];
volatile uint16_t ikbd_mode, ikbd_packet_len, ikbd_packet_index, joystick0_state, joystick1_state;
volatile uint8_t last_key, arrow_key_bits, key_mouse_direction;
uint8_t ikbd_packet[IKBD_PACKET_BYTES];
const uint8_t ikbd_packet_lengths[IKBD_PACKET_KINDS] = {8, 6, 3, 3, 3, 3, 7, 3, 2, 2};

uint8_t hw_read8(uint32_t addr)
{
    if (addr == ACIA_STATUS)
        return ACIA_IRQ | ACIA_RX_FULL;
    if (addr == ACIA_DATA) {
        data_reads++;
        return next_byte < (int)sizeof incoming ? incoming[next_byte++] : 0;
    }
    return 0;
}

int main(void)
{
    for (int interrupt = 0; interrupt < (int)sizeof incoming && next_byte < (int)sizeof incoming; interrupt++)
        ikbd_read_byte();
    printf("up, up released, A: data reads %d, last_key %d, arrows %d\n", data_reads, last_key, arrow_key_bits);
    return 0;
}
