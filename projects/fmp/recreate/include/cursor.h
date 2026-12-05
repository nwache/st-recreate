/* The mouse cursor's C side (src/cursor.c): the background saved under it. */
#ifndef FMP_CURSOR_H
#define FMP_CURSOR_H

#include <stdint.h>

#include "fmp.h"

#define CURSOR_HEIGHT       FMP_ADDR(0x2a268u)   /* word: rows - 1; negative = no cursor */
#define CURSOR_X            FMP_ADDR(0x2a26eu)
#define CURSOR_Y            FMP_ADDR(0x2a270u)
#define CURSOR_SCREEN_ADDR  FMP_ADDR(0x2a278u)   /* pointer: where the background was saved from */
#define CURSOR_BACKGROUND   FMP_ADDR(0x2a27cu)   /* 16 bytes a row */
#define CURSOR_VISIBLE      FMP_ADDR(0x2a276u)   /* byte: 0xff shown, 0 hidden */
#define CURSOR_DRAWN_X      FMP_ADDR(0x2a26au)   /* word: set_mouse_hidden(0) clears it (where the cursor was drawn) */
#define CURSOR_DRAWN_Y      FMP_ADDR(0x2a26cu)
#define CURSOR_DRAWN_SCREEN FMP_ADDR(0x2a272u)   /* pointer: the screen the cursor was drawn on */
#define SCREEN_FRONT_PTR    FMP_ADDR(0x2ab48u)
#define CURSOR_ROW_BYTES    16                   /* one 16-pixel group, four planes */
#define CURSOR_SHOWN        0xff

void save_cursor_background(uint8_t *image);                                           /* $26B16 */
void restore_cursor_background(uint8_t *image);                                        /* $26B5E */
void set_mouse_hidden(uint8_t *image, int16_t hide);                                   /* $26C3C */

#define CURSOR_SHAPE        FMP_ADDR(0x2a3a0u)   /* pointer: the mouse cursor's current shape */
#define CURSOR_SHAPES       FMP_ADDR(0x2a37cu)   /* pointer per shape 1..: the shapes set_mouse_cursor_shape can pick */
#define CURSOR_SHAPE_KEEP   (-1)
#define CURSOR_SHAPE_CUSTOM 0
#define MODE_CURSOR_SHAPES  FMP_ADDR(0x2986au)   /* pointer per action mode: its cursor shape */
#define MOUSE_CLAMPED       FMP_ADDR(0x2a1a8u)   /* byte: the pointer is kept inside the box below */
#define MOUSE_MIN_X         FMP_ADDR(0x2a254u)   /* words: the box, x min, y min, x max, y max */
#define MOUSE_MIN_Y         FMP_ADDR(0x2a256u)
#define MOUSE_MAX_X         FMP_ADDR(0x2a258u)
#define MOUSE_MAX_Y         FMP_ADDR(0x2a25au)
void clamp_mouse_position(uint8_t *image);                                             /* $267DE */
uint32_t set_mouse_cursor_shape(uint8_t *image, int16_t shape, uint32_t custom);       /* $26ADC */
#define VBLQUEUE            0x456u               /* TOS system variable: pointer to the VBL routines' slots (absolute) */
#define VBL_SLOTS_SEARCHED  7                    /* install_mouse_vbl_sv looks at the first seven */
#define VBL_SLOT_BYTES      4u                   /* a slot: a routine's address */
#define MOUSE_CURSOR_VBL    FMP_ADDR(0x26c88u)   /* the VBL routine that draws the cursor (asm) */
#define MOUSE_VBL_SLOT      FMP_ADDR(0x2a264u)   /* pointer: the queue slot it was put in */
void install_mouse_vbl_sv(uint8_t *image);                                             /* $26C18 */
void remove_mouse_vbl_sv(uint8_t *image);                                              /* $26C32 */
#define INSTALL_MOUSE_VBL_SV FMP_ADDR(0x26c18u)  /* the two routines' entries, for Supexec */
#define REMOVE_MOUSE_VBL_SV FMP_ADDR(0x26c32u)
#define MOUSE_START_X       160                  /* init_mouse_cursor: the screen's middle */
#define MOUSE_START_Y       100
void init_mouse_cursor(uint8_t *image);                                                /* $26D2E */
void remove_mouse_cursor(uint8_t *image);                                              /* $26D52 */
#define CURSOR_MASK_OFFSET  32                   /* a cursor shape: 16 data words, then 16 mask words */
#define CURSOR_ROWS         16
#define CURSOR_ALL_PLANES   0xffffffffu          /* mouse_cursor_vbl's plane mask away from the right edge ... */
#define CURSOR_RIGHT_X      304                  /* ... and past this x, a word per pixel from CURSOR_EDGE_MASKS */
#define CURSOR_EDGE_MASKS   FMP_ADDR(0x2a3a4u)
#define CURSOR_BOTTOM_Y     184                  /* past this y the cursor loses a row a pixel */
void draw_cursor_sprite(uint8_t *image, uint32_t plane_mask);                         /* $26B86 (glue) */
void mouse_cursor_vbl(uint8_t *image);                                                 /* $26C88 */
#define KEY_MOUSE_DIRECTION FMP_ADDR(0x2a1a0u)   /* byte: the joystick / arrow keys' direction bits (low four) */
#define KEY_MOUSE_DIRECTIONS 0xf
#define KEY_MOUSE_SPEED     FMP_ADDR(0x2a1aau)   /* word: ikbd_vbl's step, as a left shift */
#define KEY_MOUSE_DX        FMP_ADDR(0x26770u)   /* word per direction, in TEXT: the step across ... */
#define KEY_MOUSE_DY        FMP_ADDR(0x26792u)   /* ... and down */
#define LSL_COUNT_MASK      63                   /* a register shift count: mod 64 */
#define WORD_BITS           16
void ikbd_vbl(uint8_t *image);                                                         /* $267B4 */
void set_action_mode(uint8_t *image, int16_t mode);                                    /* $113D8 */

#endif
