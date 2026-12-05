/* ikbd module: the IKBD driver, verified against the original by test/test_catalog.py (gen_batch106.py ...). */
#include "machine.h"
#include "hw.h"
#include "ikbd.h"
#include "misc.h"
#include "tos.h"
#include "cursor.h"
#include "menu.h"
#include "board_view.h"

/* $26868 (glue: d1 the byte): until the ACIA's transmit register is empty (its status's TDRE bit), then the byte into
 * its data port; d0 kept */
void ikbd_send_byte(uint8_t *image, uint32_t byte)
{
    (void)image;
    while (!(hw_read8(ACIA_STATUS) & ACIA_TX_EMPTY))
        ;
    hw_write8(ACIA_DATA, (uint8_t)byte);
}

/* the VBL queue's slot holding `routine`, among the first IKBD_VBL_SLOTS; the last of them when none does (the
 * original's dbeq leaves its pointer past the slot it last tested). The last slot is not tested: it is the one returned
 * whether it holds the routine or not */
static uint32_t vbl_slot_holding(uint8_t *image, uint32_t routine)
{
    uint32_t slot = be32(image + IKBD_VBL_QUEUE);
    for (int n = 0; n < IKBD_VBL_SLOTS - 1; n++, slot += IKBD_VBL_SLOT_BYTES)
        if (be32(image + slot) == routine)
            break;
    return slot;
}

/* $2673E (the two installs' shared tail): ikbd_vbl in the VBL queue's first free slot, the ACIA vector saved and
 * acia_interrupt put in it, the driver marked in */
static void ikbd_hook(uint8_t *image)
{
    wr32(image + vbl_slot_holding(image, 0), IKBD_VBL);
    wr32(image + SAVED_ACIA_VECTOR, be32(image + ACIA_VECTOR));
    wr32(image + ACIA_VECTOR, ACIA_INTERRUPT);
    image[IKBD_INSTALLED] = IKBD_INSTALLED_ON;
}

/* $2671A (supervisor, interrupts masked): the IKBD reset, then the hooks */
void ikbd_reset_install_sv(uint8_t *image)
{
    mask_interrupts();
    ikbd_send_byte(image, IKBD_CMD_RESET);
    ikbd_send_byte(image, IKBD_CMD_RESET_ARG);
    ikbd_hook(image);
}

/* $2672E (supervisor, interrupts masked as above): joystick event reporting and the mouse as cursor keys, then the
 * hooks */
void ikbd_mode0_install_sv(uint8_t *image)
{
    mask_interrupts();
    ikbd_send_byte(image, IKBD_CMD_JOYSTICK_EVENTS);
    ikbd_send_byte(image, IKBD_CMD_MOUSE_KEYCODES);
    ikbd_hook(image);
}

/* $2683C (supervisor, interrupts masked): ikbd_vbl's slot cleared (the last searched when it is in none), the ACIA
 * vector put back, the IKBD reset command, the driver marked out */
void ikbd_remove_sv(uint8_t *image)
{
    mask_interrupts();
    wr32(image + vbl_slot_holding(image, IKBD_VBL), 0);
    wr32(image + ACIA_VECTOR, be32(image + SAVED_ACIA_VECTOR));
    ikbd_send_byte(image, IKBD_CMD_RESET);
    image[IKBD_INSTALLED] = 0;
}

/* $266A2: mode 0, the mouse; installed through Supexec (ikbd_mode0_install_sv). All registers kept */
void ikbd_install_mode0(uint8_t *image)
{
    wr16(image + IKBD_MODE, IKBD_MODE_MOUSE);
    SUPEXEC(image, IKBD_MODE0_INSTALL_SV, ikbd_mode0_install_sv);
}

/* $266C2: mode 2, installed through Supexec (ikbd_reset_install_sv) */
void ikbd_install_mode2(uint8_t *image)
{
    wr16(image + IKBD_MODE, IKBD_MODE_2);
    SUPEXEC(image, IKBD_RESET_INSTALL_SV, ikbd_reset_install_sv);
}

/* $266E2: mode 3, the mouse with the joystick fire as its button, installed through the same routine as mode 2 */
void ikbd_install_mode3(uint8_t *image)
{
    wr16(image + IKBD_MODE, IKBD_MODE_MOUSE_FIRE);
    SUPEXEC(image, IKBD_RESET_INSTALL_SV, ikbd_reset_install_sv);
}

/* $26702: the driver removed through Supexec (ikbd_remove_sv); the mode left as it is */
void ikbd_remove(uint8_t *image)
{
    SUPEXEC(image, IKBD_REMOVE_SV, ikbd_remove_sv);
}

/* the packet handlers ($269C0 / $269C8): the joystick's report into its state word -- the byte as the word's low half;
 * the high half the report too in mode 0, else the report without its fire bit */
static void joystick_packet(uint8_t *image, uint32_t state)
{
    uint8_t report = image[IKBD_PACKET_DATA];
    wr16(image + state, report);
    if (be16(image + IKBD_MODE) != IKBD_MODE_MOUSE)
        image[state] = (uint8_t)((image[state] & ~JOYSTICK_FIRE) | (report & ~JOYSTICK_FIRE));
    else
        image[state] = report;
}

/* $269F2: a relative mouse packet -- the header's buttons into MOUSE_BUTTONS and (either one) bit 7 of joystick 1's
 * state, dx / dy sign-extended into MOUSE_DX / MOUSE_DY and added to the pointer, then clamp_mouse_position */
static void mouse_packet(uint8_t *image)
{
    uint8_t buttons = image[IKBD_PACKET_HEADER] & MOUSE_PACKET_BUTTONS;
    image[MOUSE_BUTTONS] = buttons;
    image[JOYSTICK1_STATE] = (uint8_t)((image[JOYSTICK1_STATE] & ~JOYSTICK_FIRE) | (buttons ? JOYSTICK_FIRE : 0));
    int16_t dx = (int8_t)image[IKBD_PACKET_DATA], dy = (int8_t)image[IKBD_PACKET_DATA2];
    wr16(image + MOUSE_DX, (uint16_t)dx);
    wr16(image + MOUSE_X, (uint16_t)(be16(image + MOUSE_X) + dx));
    wr16(image + MOUSE_DY, (uint16_t)dy);
    wr16(image + MOUSE_Y, (uint16_t)(be16(image + MOUSE_Y) + dy));
    clamp_mouse_position(image);
}

/* a complete packet to the handler IKBD_PACKET_HANDLERS holds for it (the original pushes the pointer and rts's
 * to it); the status's low byte comes back as the handler leaves it in d2: the joysticks' load IKBD_MODE there */
static uint8_t dispatch_packet(uint8_t *image, uint8_t status)
{
    uint32_t handler = be32(image + IKBD_PACKET_HANDLERS + image[IKBD_PACKET]);
    if (handler == IKBD_JOYSTICK0_PACKET || handler == IKBD_JOYSTICK1_PACKET) {
        joystick_packet(image, handler == IKBD_JOYSTICK0_PACKET ? JOYSTICK0_STATE : JOYSTICK1_STATE);
        return (uint8_t)be16(image + IKBD_MODE);
    }
    if (handler == IKBD_MOUSE_PACKET)
        mouse_packet(image);
#ifndef FMP_TARGET
    else if (handler != IKBD_IGNORE_PACKET)
        os_refused(0);                           /* the game's table holds only these four (host: refused) */
#endif
    return status;
}

/* a scancode below the packet headers: a key of KEY_BIT_TABLE sets (pressed) or clears (released) its bit in
 * ARROW_KEY_BITS; any other is LAST_KEY, 0 for a release, through SCANCODE_REMAP_TABLE when KEYBOARD_REMAP. Returns
 * the low byte the original leaves in d2: the key's bit (pressed) or its complement (released), the end marker's 0
 * for any other key */
static uint8_t scancode(uint8_t *image, uint8_t code)
{
    uint8_t key = code & SCANCODE_MASK;
    uint32_t entry_at = be32(image + KEY_BIT_TABLE);
    uint16_t entry;
    while ((entry = be16(image + entry_at)) != 0) {
        entry_at += 2;
        if ((uint8_t)entry == key) {
            uint8_t bit = (uint8_t)(entry >> 8);
            if (code & SCANCODE_RELEASE) {
                image[ARROW_KEY_BITS] &= (uint8_t)~bit;
                return (uint8_t)~bit;
            }
            image[ARROW_KEY_BITS] |= bit;
            return bit;
        }
    }
    if (code & SCANCODE_RELEASE)
        key = 0;
    if (be16(image + KEYBOARD_REMAP))
        key = image[SCANCODE_REMAP_TABLE + key];
    image[LAST_KEY] = key;
    return 0;
}

/* $268AA (registers d0-d2 / a0-a1 changed): one byte from the ACIA that interrupts. From the IKBD: a scancode, a
 * packet header (it opens the packet: the header, its length, index 2, the handler's offset) or the next byte of the
 * open packet, handled when the packet is complete. From the MIDI ACIA: read and dropped. Either way, when the status
 * byte -- or what has replaced it in d2, see scancode() and dispatch_packet() -- has its overrun bit, the data port
 * is read again; then KEY_MOUSE_DIRECTION from ARROW_KEY_BITS and joystick 0 (and 1 in mode 3), joystick 0 cleared */
void ikbd_read_byte(uint8_t *image)
{
    uint32_t data_port = ACIA_DATA;
    uint8_t status = hw_read8(ACIA_STATUS);      /* d2's low byte from here on */
    if (!(status & ACIA_IRQ)) {
        data_port = MIDI_ACIA_DATA;
        status = hw_read8(MIDI_ACIA_STATUS);
        (void)hw_read8(MIDI_ACIA_DATA);
    } else if (status & ACIA_RX_FULL) {
        uint8_t byte = hw_read8(ACIA_DATA);
        uint16_t index = be16(image + IKBD_PACKET_INDEX);
        if (index) {
            image[IKBD_PACKET + (int16_t)index] = byte;   /* (0,a0,d1.w): the index is signed */
            wr16(image + IKBD_PACKET_INDEX, (uint16_t)(index + 1));
            if (index >= be16(image + IKBD_PACKET_LEN)) {
                wr16(image + IKBD_PACKET_INDEX, 0);
                status = dispatch_packet(image, status);
            }
        } else if (byte >= IKBD_PACKET_FIRST_HEADER) {
            uint8_t kind = (uint8_t)(byte - IKBD_PACKET_FIRST_HEADER);
            image[IKBD_PACKET_HEADER] = byte;
            wr16(image + IKBD_PACKET_LEN, image[IKBD_PACKET_LENGTHS + kind]);
            wr16(image + IKBD_PACKET_INDEX, IKBD_PACKET_FIRST_INDEX);
            image[IKBD_PACKET] = (uint8_t)(kind * IKBD_HANDLER_BYTES);
        } else {
            status = scancode(image, byte);
        }
    }
    if (status & ACIA_OVERRUN)
        (void)hw_read8(data_port);
    uint8_t direction = image[ARROW_KEY_BITS] | image[JOYSTICK0_STATE];
    if (be16(image + IKBD_MODE) == IKBD_MODE_MOUSE_FIRE)
        direction |= image[JOYSTICK1_STATE];
    image[KEY_MOUSE_DIRECTION] = direction;
    wr16(image + JOYSTICK0_STATE, 0);
}

/* $26880 (the ACIA interrupt, registers kept): ikbd_read_byte until the MFP's GPIP shows the ACIAs' line idle (high),
 * then the in-service bit cleared */
void acia_interrupt(uint8_t *image)
{
    do
        ikbd_read_byte(image);
    while (!(hw_read8(MFP_GPIP) & GPIP_ACIA_IRQ));
    hw_bclr8(MFP_ISRB, ISRB_ACIA);
}
