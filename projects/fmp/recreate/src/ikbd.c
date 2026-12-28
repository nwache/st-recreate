/* ikbd module: the IKBD driver, verified against the original on the target (make test; gen_batch106.py ...). Native
 * (batch 135): the driver's state -- the packet handlers and lengths, the packet, the keys, joysticks and mouse, the
 * key and remap tables -- is defined here, pinned (include/fmp_at.h), its initializers FULL.PRG's. What the ACIA
 * interrupt writes and the main program reads is volatile. */
#include "machine.h"
#include "fmp_at.h"
#include "hw.h"
#include "ikbd.h"
#include "misc.h"
#include "tos.h"
#include "cursor.h"
#include "menu.h"
#include "board_view.h"
#include "ste.h"

/* the packet handlers, by header - $f6 (their entries in the original, inside ikbd_read_byte's code) */
#define IKBD_JOYSTICK0_PACKET FMP_TOKEN(0x269c0u, ikbd_joystick0_packet)
#define IKBD_JOYSTICK1_PACKET FMP_TOKEN(0x269c8u, ikbd_joystick1_packet)
#define IKBD_IGNORE_PACKET  FMP_TOKEN(0x269f0u, ikbd_ignore_packet)
#define IKBD_MOUSE_PACKET   FMP_TOKEN(0x269f2u, ikbd_mouse_packet)
#ifndef FMP_PINNED
static FMP_TOKEN_DEFINE(ikbd_joystick0_packet);
static FMP_TOKEN_DEFINE(ikbd_joystick1_packet);
static FMP_TOKEN_DEFINE(ikbd_ignore_packet);
static FMP_TOKEN_DEFINE(ikbd_mouse_packet);
#endif

FMP_AT(0x2a15e) const uint32_t ikbd_packet_handlers[IKBD_PACKET_KINDS] = {
    IKBD_IGNORE_PACKET, IKBD_IGNORE_PACKET, IKBD_MOUSE_PACKET, IKBD_MOUSE_PACKET, IKBD_MOUSE_PACKET, IKBD_MOUSE_PACKET,
    IKBD_IGNORE_PACKET, IKBD_IGNORE_PACKET, IKBD_JOYSTICK0_PACKET, IKBD_JOYSTICK1_PACKET,
};
FMP_AT(0x2a186) uint32_t saved_acia_vector;
FMP_AT(0x2a1c4) const uint16_t key_bits[KEY_BITS_ENTRIES] = {0x8039, 0x0148, 0x0250, 0x044b, 0x084d, 0};
FMP_AT(0x2a18a) const uint16_t *key_bit_table = key_bits;
FMP_AT(0x2a18e) uint16_t keyboard_remap;
FMP_AT(0x2a190) uint8_t ikbd_installed;
FMP_AT(0x2a192) volatile uint16_t ikbd_mode = IKBD_MODE_NONE;
FMP_AT(0x2a194) volatile uint16_t ikbd_packet_len;
FMP_AT(0x2a196) volatile uint16_t ikbd_packet_index;
FMP_AT(0x2a198) volatile uint8_t last_key;
FMP_AT(0x2a19a) volatile uint8_t arrow_key_bits;
FMP_AT(0x2a19c) volatile uint8_t mouse_buttons;
FMP_AT(0x2a19e) volatile uint16_t joystick0_state;
FMP_AT(0x2a1a0) volatile uint8_t key_mouse_direction;
FMP_AT(0x2a1a4) volatile uint16_t joystick1_state;
FMP_AT(0x2a1ac) volatile int16_t mouse_x;
FMP_AT(0x2a1ae) volatile int16_t mouse_y;
FMP_AT(0x2a1b0) uint8_t ikbd_packet[IKBD_PACKET_BYTES];
FMP_AT(0x2a1ba) const uint8_t ikbd_packet_lengths[IKBD_PACKET_KINDS] = {8, 6, 3, 3, 3, 3, 7, 3, 2, 2};
/* a QWERTY key's scancode -> the one the same letter has on the French keyboard, which the game's keys are laid out for:
 * A and Q, W and Z, M and the key right of L swapped. THE BUG: the original swaps the last with the comma's key ($33),
 * M's neighbour, so on a QWERTY keyboard M did nothing (no tide forecast, no M in a name). The release swaps M's ($32) */
#ifdef FMP_PINNED
#define REMAP_RIGHT_OF_L 0x33
#define REMAP_M     0x32
#define REMAP_COMMA 0x27
#else
#define REMAP_RIGHT_OF_L 0x32
#define REMAP_M     0x27
#define REMAP_COMMA 0x33
#endif
FMP_AT(0x2a1d0) const uint8_t scancode_remap_table[SCANCODES] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x1e, 0x2c, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x10, 0x1f,
    0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, REMAP_RIGHT_OF_L, 0x28, 0x29, 0x2a, 0x2b, 0x11, 0x2d, 0x2e, 0x2f,
    0x30, 0x31, REMAP_M, REMAP_COMMA, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f,
    0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f,
    0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f,
    0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f,
    0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f,
};
FMP_AT(0x2a250) int16_t mouse_dx;
FMP_AT(0x2a252) int16_t mouse_dy;

/* a word's high byte, which the original addresses on its own (the 68000 is big-endian) */
static inline volatile uint8_t *high_byte(volatile uint16_t *word)
{
    return (volatile uint8_t *)word;
}

/* $26868 (glue: d1 the byte): until the ACIA's transmit register is empty (its status's TDRE bit), then the byte into
 * its data port; d0 kept */
void ikbd_send_byte(uint32_t byte)
{
    while (!(hw_read8(ACIA_STATUS) & ACIA_TX_EMPTY))
        ;
    hw_write8(ACIA_DATA, (uint8_t)byte);
}

/* the VBL queue's slot holding `routine`, among the first IKBD_VBL_SLOTS; the last of them when none does (the
 * original's dbeq leaves its pointer past the slot it last tested). The last slot is not tested: it is the one returned
 * whether it holds the routine or not */
static uint32_t *vbl_slot_holding(uint32_t routine)
{
    uint32_t *slot = (uint32_t *)(uintptr_t)be32(LOW_MEMORY + IKBD_VBL_QUEUE);
    for (int n = 0; n < IKBD_VBL_SLOTS - 1; n++, slot++)
        if (*slot == routine)
            break;
    return slot;
}

/* $2673E (the two installs' shared tail): ikbd_vbl in the VBL queue's first free slot, the ACIA vector saved and
 * acia_interrupt put in it, the driver marked in */
static void ikbd_hook(void)
{
    *vbl_slot_holding(0) = IKBD_VBL;
    saved_acia_vector = be32(LOW_MEMORY + ACIA_VECTOR);
    wr32(LOW_MEMORY + ACIA_VECTOR, ACIA_INTERRUPT);
    ikbd_installed = IKBD_INSTALLED_ON;
}

/* $2671A (supervisor, interrupts masked): the IKBD reset, then the hooks */
void ikbd_reset_install_sv(void)
{
    mask_interrupts();
    ikbd_send_byte(IKBD_CMD_RESET);
    ikbd_send_byte(IKBD_CMD_RESET_ARG);
    ikbd_hook();
}

/* $2672E (supervisor, interrupts masked as above): joystick event reporting and the mouse as cursor keys, then the
 * hooks */
void ikbd_mode0_install_sv(void)
{
    mask_interrupts();
    ikbd_send_byte(IKBD_CMD_JOYSTICK_EVENTS);
    ikbd_send_byte(IKBD_CMD_MOUSE_KEYCODES);
    ikbd_hook();
}

/* $2683C (supervisor, interrupts masked): ikbd_vbl's slot cleared (the last searched when it is in none), the ACIA
 * vector put back, the IKBD reset command, the driver marked out */
void ikbd_remove_sv(void)
{
    mask_interrupts();
    *vbl_slot_holding(IKBD_VBL) = 0;
    wr32(LOW_MEMORY + ACIA_VECTOR, saved_acia_vector);
    ikbd_send_byte(IKBD_CMD_RESET);
#ifndef FMP_PINNED
    ikbd_send_byte(IKBD_CMD_RESET_ARG);          /* A FIX OF THE ORIGINAL: $80 alone resets nothing, the IKBD waits for $01 */
#endif
    ikbd_installed = 0;
}

/* $266A2: mode 0, the mouse; installed through Supexec (ikbd_mode0_install_sv). All registers kept */
void ikbd_install_mode0(void)
{
    ikbd_mode = IKBD_MODE_MOUSE;
    SUPEXEC(IKBD_MODE0_INSTALL_SV, ikbd_mode0_install_sv);
}

/* $266C2: mode 2, installed through Supexec (ikbd_reset_install_sv) */
void ikbd_install_mode2(void)
{
    ikbd_mode = IKBD_MODE_2;
    SUPEXEC(IKBD_RESET_INSTALL_SV, ikbd_reset_install_sv);
}

/* $266E2: mode 3, the mouse with the joystick fire as its button, installed through the same routine as mode 2 */
void ikbd_install_mode3(void)
{
    ikbd_mode = IKBD_MODE_MOUSE_FIRE;
    SUPEXEC(IKBD_RESET_INSTALL_SV, ikbd_reset_install_sv);
}

/* $26702: the driver removed through Supexec (ikbd_remove_sv); the mode left as it is */
void ikbd_remove(void)
{
    SUPEXEC(IKBD_REMOVE_SV, ikbd_remove_sv);
}

/* the packet handlers ($269C0 / $269C8): the joystick's report into its state word -- the byte as the word's low half;
 * the high half the report too in mode 0, else the report without its fire bit */
static void joystick_packet(volatile uint16_t *state)
{
    uint8_t report = ikbd_packet[IKBD_PACKET_DATA];
    *state = report;
    volatile uint8_t *high = high_byte(state);
    if (ikbd_mode != IKBD_MODE_MOUSE)
        *high = (uint8_t)((*high & ~JOYSTICK_FIRE) | (report & ~JOYSTICK_FIRE));
    else
        *high = report;
}

/* $269F2: a relative mouse packet -- the header's buttons into mouse_buttons and (either one) bit 7 of joystick 1's
 * state, dx / dy sign-extended into mouse_dx / mouse_dy and added to the pointer, then clamp_mouse_position */
static void mouse_packet(void)
{
    uint8_t buttons = ikbd_packet[IKBD_PACKET_HEADER] & MOUSE_PACKET_BUTTONS;
    mouse_buttons = buttons;
    volatile uint8_t *fire = high_byte(&joystick1_state);
    *fire = (uint8_t)((*fire & ~JOYSTICK_FIRE) | (buttons ? JOYSTICK_FIRE : 0));
    int16_t dx = (int8_t)ikbd_packet[IKBD_PACKET_DATA], dy = (int8_t)ikbd_packet[IKBD_PACKET_DATA2];
    mouse_dx = dx;
    mouse_x = (int16_t)(mouse_x + dx);
    mouse_dy = dy;
    mouse_y = (int16_t)(mouse_y + dy);
    clamp_mouse_position();
}

/* a complete packet to the handler ikbd_packet_handlers holds for it (the original pushes the pointer and rts's
 * to it); the status's low byte comes back as the handler leaves it in d2: the joysticks' load ikbd_mode there */
static uint8_t dispatch_packet(uint8_t status)
{
    uint32_t handler = ikbd_packet_handlers[ikbd_packet[IKBD_PACKET_OFFSET] / IKBD_HANDLER_BYTES];
    if (handler == IKBD_JOYSTICK0_PACKET || handler == IKBD_JOYSTICK1_PACKET) {
        joystick_packet(handler == IKBD_JOYSTICK0_PACKET ? &joystick0_state : &joystick1_state);
        return (uint8_t)ikbd_mode;
    }
    if (handler == IKBD_MOUSE_PACKET)
        mouse_packet();
    return status;
}

/* a scancode below the packet headers: a key of key_bit_table sets (pressed) or clears (released) its bit in
 * arrow_key_bits; any other is last_key, 0 for a release, through scancode_remap_table when keyboard_remap. Returns
 * the low byte the original leaves in d2: the key's bit (pressed) or its complement (released), the end marker's 0
 * for any other key */
static uint8_t scancode(uint8_t code)
{
#ifdef FMP_STE
    if (ste_key(code))                           /* the release build's V, C, X (include/ste.h): not the game's */
        return 0;
#endif
    uint8_t key = code & SCANCODE_MASK;
    const uint16_t *entry_at = key_bit_table;
    uint16_t entry;
    while ((entry = *entry_at++) != 0) {
        if ((uint8_t)entry == key) {
            uint8_t bit = (uint8_t)(entry >> 8);
            if (code & SCANCODE_RELEASE) {
                arrow_key_bits &= (uint8_t)~bit;
                return (uint8_t)~bit;
            }
            arrow_key_bits |= bit;
            return bit;
        }
    }
    if (code & SCANCODE_RELEASE)
        key = 0;
    if (keyboard_remap)
        key = scancode_remap_table[key];
    last_key = key;
    return 0;
}

/* $268AA (registers d0-d2 / a0-a1 changed): one byte from the ACIA that interrupts. From the IKBD: a scancode, a
 * packet header (it opens the packet: the header, its length, index 2, the handler's offset) or the next byte of the
 * open packet, handled when the packet is complete. From the MIDI ACIA: read and dropped. Either way, when the status
 * byte has its overrun bit, the data port is read again -- in the pinned builds, as the original, the byte that has
 * replaced it in d2 by then (see scancode() and dispatch_packet()); in the release, the status as read (STATUS.md,
 * "Known bugs fixed", 18); then key_mouse_direction from arrow_key_bits and joystick 0 (and 1 in mode 3), joystick 0 cleared */
void ikbd_read_byte(void)
{
    uint32_t data_port = ACIA_DATA;
    uint8_t status = hw_read8(ACIA_STATUS);      /* d2's low byte from here on */
#ifndef FMP_PINNED
    /* A FIX OF THE ORIGINAL, in the release build only (STATUS.md, "Known bugs fixed", 18): the overrun test below reads
     * d2, which a scancode or a packet has replaced by then -- a table key's release leaves its bit's complement, bit 5
     * set, so the data port was read again and the next byte of a packet lost. The release tests the status it read
     * (the MIDI ACIA's, read below, stays in `status`: nothing replaces it) */
    const uint8_t keyboard_status = status;
#endif
    if (!(status & ACIA_IRQ)) {
        data_port = MIDI_ACIA_DATA;
        status = hw_read8(MIDI_ACIA_STATUS);
        (void)hw_read8(MIDI_ACIA_DATA);
    } else if (status & ACIA_RX_FULL) {
        uint8_t byte = hw_read8(ACIA_DATA);
        uint16_t index = ikbd_packet_index;
        if (index) {
            ikbd_packet[(int16_t)index] = byte;   /* (0,a0,d1.w): the index is signed */
            ikbd_packet_index = (uint16_t)(index + 1);
            if (index >= ikbd_packet_len) {
                ikbd_packet_index = 0;
                status = dispatch_packet(status);
            }
        } else if (byte >= IKBD_PACKET_FIRST_HEADER) {
            uint8_t kind = (uint8_t)(byte - IKBD_PACKET_FIRST_HEADER);
            ikbd_packet[IKBD_PACKET_HEADER] = byte;
            ikbd_packet_len = ikbd_packet_lengths[kind];
            ikbd_packet_index = IKBD_PACKET_FIRST_INDEX;
            ikbd_packet[IKBD_PACKET_OFFSET] = (uint8_t)(kind * IKBD_HANDLER_BYTES);
        } else {
            status = scancode(byte);
        }
    }
#ifndef FMP_PINNED
    if (data_port == ACIA_DATA)
        status = keyboard_status;
#endif
    if (status & ACIA_OVERRUN)
        (void)hw_read8(data_port);
    uint8_t direction = arrow_key_bits | *high_byte(&joystick0_state);
    if (ikbd_mode == IKBD_MODE_MOUSE_FIRE)
        direction |= *high_byte(&joystick1_state);
    key_mouse_direction = direction;
    joystick0_state = 0;
}

/* $26880 (the ACIA interrupt, registers kept): ikbd_read_byte until the MFP's GPIP shows the ACIAs' line idle (high),
 * then the in-service bit cleared */
void acia_interrupt(void)
{
    do
        ikbd_read_byte();
    while (!(hw_read8(MFP_GPIP) & GPIP_ACIA_IRQ));
    hw_bclr8(MFP_ISRB, ISRB_ACIA);
}
