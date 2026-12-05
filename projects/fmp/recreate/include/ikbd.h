/* The IKBD driver (module ikbd, $266A2): the ACIA send, the supervisor install / remove routines and their Supexec
 * wrappers, the ACIA interrupt and its packet reader. */
#ifndef FMP_IKBD_H
#define FMP_IKBD_H

#include <stdint.h>

#include "addrs.h"

#define ACIA_STATUS         0xfffc00u            /* the IKBD 6850 ACIA's status register ... */
#define ACIA_TX_EMPTY       0x02                 /* ... bit 1, TDRE: the transmit register is empty */
#define ACIA_DATA           0xfffc02u            /* ... and its data port */
#define ACIA_RX_FULL        0x01                 /* status bit 0, RDRF: a byte has been received */
#define ACIA_OVERRUN        0x20                 /* status bit 5, OVRN: a byte was lost; the data port is read again */
#define ACIA_IRQ            0x80                 /* status bit 7, IRQ: this ACIA is the one interrupting */
#define MIDI_ACIA_STATUS    0xfffc04u            /* the MIDI ACIA's status and data: not in the kit's hardware model */
#define MIDI_ACIA_DATA      0xfffc06u
#define GPIP_ACIA_IRQ       0x10                 /* MFP GPIP bit 4: the ACIAs' interrupt line, low while one is pending */
#define ISRB_ACIA           6                    /* MFP ISRB bit 6: the ACIAs' in-service bit, cleared to end it */

void ikbd_send_byte(uint8_t *image, uint32_t byte);                                     /* $26868 (glue: d1) */
void ikbd_reset_install_sv(uint8_t *image);                                             /* $2671A (supervisor) */
void ikbd_mode0_install_sv(uint8_t *image);                                             /* $2672E (supervisor) */
void ikbd_remove_sv(uint8_t *image);                                                    /* $2683C (supervisor) */
void ikbd_install_mode0(uint8_t *image);                                                /* $266A2 */
void ikbd_install_mode2(uint8_t *image);                                                /* $266C2 */
void ikbd_install_mode3(uint8_t *image);                                                /* $266E2 */
void ikbd_remove(uint8_t *image);                                                       /* $26702 */
void acia_interrupt(uint8_t *image);                                                    /* $26880 (interrupt) */
void ikbd_read_byte(uint8_t *image);                                                    /* $268AA */
#define IKBD_MODE           FMP_ADDR(0x2a192u)   /* word: the driver's mode -- 0 mouse, 2, 3 mouse + joystick fire */
#define IKBD_MODE_MOUSE     0
#define IKBD_MODE_2         2
#define IKBD_MODE_MOUSE_FIRE 3
#define IKBD_RESET_INSTALL_SV FMP_ADDR(0x2671au) /* the supervisor routines' entries, for Supexec */
#define IKBD_MODE0_INSTALL_SV FMP_ADDR(0x2672eu)
#define IKBD_REMOVE_SV      FMP_ADDR(0x2683cu)
#define IKBD_CMD_RESET      0x80                 /* the IKBD's reset command, 0x80 0x01 */
#define IKBD_CMD_RESET_ARG  0x01
#define IKBD_CMD_JOYSTICK_EVENTS 0x14            /* joystick event reporting ... */
#define IKBD_CMD_MOUSE_KEYCODES 0x0a             /* ... and the mouse as cursor keys (mode 0's install) */
#define IKBD_VBL_QUEUE      0x456u               /* TOS's vblqueue: pointer to the VBL routines' slots (absolute) */
#define IKBD_VBL_SLOTS      8                    /* the install and the removal search eight (dbeq from 7) */
#define IKBD_VBL_SLOT_BYTES 4u
#define ACIA_VECTOR         0x118u               /* the MFP's ACIA interrupt vector (absolute) */
#define IKBD_VBL            FMP_ADDR(0x267b4u)   /* ikbd_vbl, the routine put in the queue */
#define ACIA_INTERRUPT      FMP_ADDR(0x26880u)   /* acia_interrupt, put in the ACIA vector */
#define SAVED_ACIA_VECTOR   FMP_ADDR(0x2a186u)   /* long: the ACIA vector as it was before the install */
#define IKBD_INSTALLED      FMP_ADDR(0x2a190u)   /* byte: $FF while the driver is in (st / sf) */
#define IKBD_INSTALLED_ON   0xff
/* ikbd_read_byte's state: a packet (header $f6..$ff) is gathered byte by byte, then handed to its handler */
#define IKBD_PACKET_FIRST_HEADER 0xf6            /* a byte from here up starts a packet; below it is a scancode */
#define IKBD_PACKET_HANDLERS FMP_ADDR(0x2a15eu)  /* longs: the handler per header - $f6 (pointers, relocated) */
#define IKBD_HANDLER_BYTES  4u                   /* ... so packet[0] holds (header - $f6) * 4, the handler's offset */
#define IKBD_PACKET_LEN     FMP_ADDR(0x2a194u)   /* word: the index of the packet's last byte (= its length, header included) */
#define IKBD_PACKET_INDEX   FMP_ADDR(0x2a196u)   /* word: the next byte's index in IKBD_PACKET; 0 = no packet open */
#define IKBD_PACKET         FMP_ADDR(0x2a1b0u)   /* bytes: [0] the handler offset, [1] the header, [2..] the data */
#define IKBD_PACKET_HEADER  FMP_ADDR(0x2a1b1u)
#define IKBD_PACKET_DATA    FMP_ADDR(0x2a1b2u)   /* the joystick byte, or the mouse's dx ... */
#define IKBD_PACKET_DATA2   FMP_ADDR(0x2a1b3u)   /* ... and dy */
#define IKBD_PACKET_FIRST_INDEX 2                /* a header opens the packet at index 2, after [0] and [1] */
#define IKBD_PACKET_LENGTHS FMP_ADDR(0x2a1bau)   /* bytes: IKBD_PACKET_LEN per header - $f6 */
#define IKBD_JOYSTICK0_PACKET FMP_ADDR(0x269c0u) /* the handlers the table points at */
#define IKBD_JOYSTICK1_PACKET FMP_ADDR(0x269c8u)
#define IKBD_IGNORE_PACKET  FMP_ADDR(0x269f0u)
#define IKBD_MOUSE_PACKET   FMP_ADDR(0x269f2u)
#define KEY_BIT_TABLE       FMP_ADDR(0x2a18au)   /* long: -> words (bit << 8 | scancode), 0-ended: the modifier keys */
#define ARROW_KEY_BITS      FMP_ADDR(0x2a19au)   /* byte: the modifier / arrow keys held, a bit each */
#define SCANCODE_REMAP_TABLE FMP_ADDR(0x2a1d0u)  /* bytes: a scancode's translation when KEYBOARD_REMAP */
#define SCANCODE_RELEASE    0x80                 /* a scancode's bit 7: the key was released */
#define SCANCODE_MASK       0x7f
#define JOYSTICK0_STATE     FMP_ADDR(0x2a19eu)   /* word: joystick 0's last report (high byte read, cleared per byte) */
#define JOYSTICK1_STATE     FMP_ADDR(0x2a1a4u)   /* word: joystick 1's; bit 7 of its high byte doubles as the mouse buttons */
#define JOYSTICK_FIRE       0x80                 /* a joystick report's bit 7, the fire button */
#define MOUSE_DX            FMP_ADDR(0x2a250u)   /* words: the last relative mouse packet's dx, dy */
#define MOUSE_DY            FMP_ADDR(0x2a252u)
#define MOUSE_PACKET_BUTTONS 0x03                /* a relative mouse header's two button bits */

#endif
