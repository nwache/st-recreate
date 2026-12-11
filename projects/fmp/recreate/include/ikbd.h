/* The IKBD driver (module ikbd, $266A2): the ACIA send, the supervisor install / remove routines and their Supexec
 * wrappers, the ACIA interrupt and its packet reader. Native (batch 135): its state is defined in ikbd.c, pinned
 * (include/fmp_at.h); the words the other modules still read through FMP_ADDR keep their macros there. */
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

void ikbd_send_byte(uint32_t byte);                                                    /* $26868 (glue: d1) */
void ikbd_reset_install_sv(void);                                                      /* $2671A (supervisor) */
void ikbd_mode0_install_sv(void);                                                      /* $2672E (supervisor) */
void ikbd_remove_sv(void);                                                             /* $2683C (supervisor) */
void ikbd_install_mode0(void);                                                         /* $266A2 */
void ikbd_install_mode2(void);                                                         /* $266C2 */
void ikbd_install_mode3(void);                                                         /* $266E2 */
void ikbd_remove(void);                                                                /* $26702 */
void acia_interrupt(void);                                                             /* $26880 (interrupt) */
void ikbd_read_byte(void);                                                             /* $268AA */
extern volatile uint16_t ikbd_mode;              /* $2A192: the driver's mode -- 0 mouse, 2, 3 mouse + joystick fire */
#define IKBD_MODE_NONE      0xffff               /* the initial mode, before any install */
#define IKBD_MODE_MOUSE     0
#define IKBD_MODE_2         2
#define IKBD_MODE_MOUSE_FIRE 3
/* the stubs FMP_ENTRY names in the release build (include/addrs.h) */
FMP_ENTRY_DECLARE(ikbd_reset_install_sv);
FMP_ENTRY_DECLARE(ikbd_mode0_install_sv);
FMP_ENTRY_DECLARE(ikbd_remove_sv);
FMP_ENTRY_DECLARE(ikbd_vbl);
FMP_ENTRY_DECLARE(acia_interrupt);
#define IKBD_RESET_INSTALL_SV FMP_ENTRY(0x2671au, ikbd_reset_install_sv) /* the supervisor routines' entries, for Supexec */
#define IKBD_MODE0_INSTALL_SV FMP_ENTRY(0x2672eu, ikbd_mode0_install_sv)
#define IKBD_REMOVE_SV      FMP_ENTRY(0x2683cu, ikbd_remove_sv)
#define IKBD_CMD_RESET      0x80                 /* the IKBD's reset command, 0x80 0x01 */
#define IKBD_CMD_RESET_ARG  0x01
#define IKBD_CMD_JOYSTICK_EVENTS 0x14            /* joystick event reporting ... */
#define IKBD_CMD_MOUSE_KEYCODES 0x0a             /* ... and the mouse as cursor keys (mode 0's install) */
#define IKBD_VBL_QUEUE      0x456u               /* TOS's vblqueue: pointer to the VBL routines' slots (LOW_MEMORY) */
#define IKBD_VBL_SLOTS      8                    /* the install and the removal search eight (dbeq from 7) */
#define IKBD_VBL_SLOT_BYTES 4u
#define ACIA_VECTOR         0x118u               /* the MFP's ACIA interrupt vector (LOW_MEMORY) */
#define IKBD_VBL            FMP_ENTRY(0x267b4u, ikbd_vbl)   /* ikbd_vbl, the routine put in the queue */
#define ACIA_INTERRUPT      FMP_ENTRY(0x26880u, acia_interrupt)   /* acia_interrupt, put in the ACIA vector */
extern uint32_t saved_acia_vector;               /* $2A186: the ACIA vector as it was before the install */
extern uint8_t ikbd_installed;                   /* $2A190: $FF while the driver is in (st / sf) */
#define IKBD_INSTALLED_ON   0xff
/* ikbd_read_byte's state: a packet (header $f6..$ff) is gathered byte by byte, then handed to its handler */
#define IKBD_PACKET_FIRST_HEADER 0xf6            /* a byte from here up starts a packet; below it is a scancode */
#define IKBD_PACKET_KINDS   10                   /* headers $f6..$ff */
extern const uint32_t ikbd_packet_handlers[IKBD_PACKET_KINDS];   /* $2A15E: each header's handler (entries, relocated) */
#define IKBD_HANDLER_BYTES  4u                   /* ... so packet[0] holds (header - $f6) * 4, the handler's offset */
extern volatile uint16_t ikbd_packet_len;        /* $2A194: the index of the packet's last byte (its length, header in) */
extern volatile uint16_t ikbd_packet_index;      /* $2A196: the next byte's index in ikbd_packet; 0 = no packet open */
enum { IKBD_PACKET_OFFSET, IKBD_PACKET_HEADER, IKBD_PACKET_DATA, IKBD_PACKET_DATA2, IKBD_PACKET_BYTES = 10 };
extern uint8_t ikbd_packet[IKBD_PACKET_BYTES];   /* $2A1B0: [0] the handler offset, [1] the header, [2..] the data */
#define IKBD_PACKET_FIRST_INDEX 2                /* a header opens the packet at index 2, after [0] and [1] */
extern const uint8_t ikbd_packet_lengths[IKBD_PACKET_KINDS];   /* $2A1BA: ikbd_packet_len per header - $f6 */
#define KEY_BITS_ENTRIES    6                    /* key_bits: five keys and the closing 0 */
extern const uint16_t key_bits[KEY_BITS_ENTRIES];     /* $2A1C4: (bit << 8 | scancode) per modifier key, 0-ended */
extern const uint16_t *key_bit_table;            /* $2A18A: the table in use (key_bits; fmp_main sets arrow_key_table) */
extern volatile uint8_t arrow_key_bits;          /* $2A19A: the modifier / arrow keys held, a bit each */
#define SCANCODES           128                  /* a scancode, its release bit off */
extern const uint8_t scancode_remap_table[SCANCODES];   /* $2A1D0: a scancode's translation when keyboard_remap */
extern uint16_t keyboard_remap;                  /* $2A18E: the keyboard layout in use (menu.c sets its high byte) */
extern volatile uint8_t last_key;                /* $2A198 (LAST_KEY) */
extern volatile uint8_t mouse_buttons;           /* $2A19C (MOUSE_BUTTONS) */
extern volatile uint8_t key_mouse_direction;     /* $2A1A0 (KEY_MOUSE_DIRECTION) */
extern volatile int16_t mouse_x, mouse_y;        /* $2A1AC, $2A1AE (MOUSE_X, MOUSE_Y) */
#define SCANCODE_RELEASE    0x80                 /* a scancode's bit 7: the key was released */
#define SCANCODE_MASK       0x7f
extern volatile uint16_t joystick0_state;        /* $2A19E: joystick 0's last report (high byte read, cleared per byte) */
extern volatile uint16_t joystick1_state;        /* $2A1A4: joystick 1's; bit 7 of its high byte doubles as the buttons */
#define JOYSTICK_FIRE       0x80                 /* a joystick report's bit 7, the fire button */
extern int16_t mouse_dx, mouse_dy;               /* $2A250, $2A252: the last relative mouse packet's dx, dy */
#define MOUSE_PACKET_BUTTONS 0x03                /* a relative mouse header's two button bits */

#endif
