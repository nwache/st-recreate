/* The mouse cursor (src/cursor.c): the background saved under it, its shapes, the VBL routines that draw it and move
 * it by the keys, the clamp. Native (batch 136): its state is defined in cursor.c, pinned (include/fmp_at.h). */
#ifndef FMP_CURSOR_H
#define FMP_CURSOR_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"

#define SCREEN_FRONT_PTR    FMP_ADDR(0x2ab48u)   /* screen_front (screen.h), for the image-model code */
#define CURSOR_ROW_BYTES    16                   /* one 16-pixel group, four planes */
#define CURSOR_ROWS         16
#define CURSOR_SHOWN        0xff
extern int16_t cursor_height;                    /* $2A268: rows - 1; negative = no cursor */
extern int16_t cursor_drawn_x, cursor_drawn_y;   /* $2A26A, $2A26C: where the cursor was drawn (set_mouse_hidden clears) */
extern int16_t cursor_x, cursor_y;               /* $2A26E, $2A270 */
extern uint8_t *cursor_drawn_screen;             /* $2A272: the screen the cursor was drawn on */
extern volatile uint8_t cursor_visible;          /* $2A276: CURSOR_SHOWN or 0 */
extern uint8_t *cursor_screen_addr;              /* $2A278: where the background was saved from */
extern uint8_t cursor_background[CURSOR_ROWS][CURSOR_ROW_BYTES];   /* $2A27C */

void save_cursor_background(void);                                                     /* $26B16 */
void restore_cursor_background(void);                                                  /* $26B5E */
void set_mouse_hidden(int16_t hide);                                                   /* $26C3C */

#define CURSOR_SHAPE_COUNT  9                    /* the shapes cursor_shapes picks from */
#define CURSOR_SHAPE_WORDS  32                   /* a shape: 16 data words, then 16 mask words */
#define CURSOR_MASK_OFFSET  32                   /* ...the mask's byte offset */
extern const uint16_t cursor_shape_data[CURSOR_SHAPE_COUNT][CURSOR_SHAPE_WORDS];   /* $2A3C4 */
extern const uint16_t *const cursor_shapes[CURSOR_SHAPE_COUNT];   /* $2A37C: shapes 1.. for set_mouse_cursor_shape */
#define CURSOR_SHAPES       FMP_ADDR(0x2a37cu)   /* ...the same table, for the image-model code */
extern const uint16_t *cursor_shape;             /* $2A3A0: the current shape */
#define CURSOR_SHAPE_KEEP   (-1)
#define CURSOR_SHAPE_CUSTOM 0
#define MODE_CURSOR_COUNT   9                    /* mode_cursor_shapes: a custom shape per action mode 0..8 */
#define MODE_CURSOR_DATA_SHAPES 6                /* ...the first six in mode_cursor_shape_data */
#define MODE_CURSOR_6_WORDS 34                   /* modes 6 and 7: their shapes up to the next */
#define MODE_CURSOR_7_WORDS 36
extern const uint16_t mode_cursor_shape_data[MODE_CURSOR_DATA_SHAPES][CURSOR_SHAPE_WORDS];   /* $2988E */
extern const uint16_t *const mode_cursor_shapes[MODE_CURSOR_COUNT];   /* $2986A: per action mode, its custom shape */
#define MODE_CURSOR_SHAPES  FMP_ADDR(0x2986au)   /* ...the same table, for the image-model code */
#define MOUSE_CLAMP_ON      0xff
extern volatile uint8_t mouse_clamped;           /* $2A1A8: the pointer is kept inside mouse_box */
enum { MOUSE_BOX_MIN_X, MOUSE_BOX_MIN_Y, MOUSE_BOX_MAX_X, MOUSE_BOX_MAX_Y, MOUSE_BOX_WORDS };
extern int16_t mouse_box[MOUSE_BOX_WORDS];       /* $2A254: x min, y min, x max, y max */
void clamp_mouse_position(void);                                                       /* $267DE */
const uint16_t *set_mouse_cursor_shape(int16_t shape, const uint16_t *custom);         /* $26ADC */
/* ...for callers still on the image model: the custom shape as an address, the previous one returned as one */
static inline uint32_t set_mouse_cursor_shape_at(uint8_t *image, int16_t shape, uint32_t custom)
{
    return LEGACY_ADDRESS(set_mouse_cursor_shape(shape, (const uint16_t *)(image + custom)));
}
#define VBLQUEUE            0x456u               /* TOS system variable: pointer to the VBL routines' slots (LOW_MEMORY) */
#define VBL_SLOTS_SEARCHED  7                    /* install_mouse_vbl_sv looks at the first seven */
#define MOUSE_CURSOR_VBL    FMP_ADDR(0x26c88u)   /* mouse_cursor_vbl's entry, put in the queue */
extern uint32_t *mouse_vbl_slot;                 /* $2A264: the queue slot it was put in */
void install_mouse_vbl_sv(void);                                                       /* $26C18 */
void remove_mouse_vbl_sv(void);                                                        /* $26C32 */
#define INSTALL_MOUSE_VBL_SV FMP_ADDR(0x26c18u)  /* the two routines' entries, for Supexec */
#define REMOVE_MOUSE_VBL_SV FMP_ADDR(0x26c32u)
#define MOUSE_START_X       160                  /* init_mouse_cursor: the screen's middle */
#define MOUSE_START_Y       100
void init_mouse_cursor(void);                                                          /* $26D2E */
void remove_mouse_cursor(void);                                                        /* $26D52 */
#define CURSOR_ALL_PLANES   0xffffffffu          /* mouse_cursor_vbl's plane mask away from the right edge ... */
#define CURSOR_RIGHT_X      304                  /* ... and past this x, a word per pixel from cursor_edge_masks */
#define CURSOR_EDGE_PIXELS  16                   /* the masks: one per pixel past CURSOR_RIGHT_X */
extern const uint16_t cursor_edge_masks[CURSOR_EDGE_PIXELS];   /* $2A3A4 */
#define CURSOR_BOTTOM_Y     184                  /* past this y the cursor loses a row a pixel */
void draw_cursor_sprite(uint32_t plane_mask);                                          /* $26B86 (glue) */
void mouse_cursor_vbl(void);                                                           /* $26C88 */
#define KEY_MOUSE_DIRECTION FMP_ADDR(0x2a1a0u)   /* key_mouse_direction (ikbd.h), for the image-model code */
#define KEY_MOUSE_DIRECTIONS 0xf
#define KEY_MOUSE_STEPS     17                   /* a step table: 16 directions and a pad word */
extern uint16_t key_mouse_speed;                 /* $2A1AA: ikbd_vbl's step, as a left shift */
extern const int16_t key_mouse_dx[KEY_MOUSE_STEPS];   /* $26770, in TEXT: the step across per direction ... */
extern const int16_t key_mouse_dy[KEY_MOUSE_STEPS];   /* $26792: ... and down */
#define LSL_COUNT_MASK      63                   /* a register shift count: mod 64 */
#define WORD_BITS           16
void ikbd_vbl(void);                                                                   /* $267B4 */
void set_action_mode(int16_t mode);                                                     /* $113D8 */

#endif
