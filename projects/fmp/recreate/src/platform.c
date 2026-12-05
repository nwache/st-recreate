/* platform module helpers, verified against the original by test/test_catalog.py (gen_misc.py). */
#include "machine.h"
#include "misc.h"
#include "hex.h"
#include "tos.h"
#include "sched.h"
#include "hw.h"
#include "cursor.h"

/* $19304: 32 entries x 4 words: each word is the entry's default (its FIRST word, for all four) when
 * that flag bit is set, else 0 */
void init_settings_record(uint8_t *image, uint32_t record, int16_t flags)
{
    for (int entry = 0; entry < SETTINGS_ENTRIES; entry++) {
        uint16_t value = be16(image + SETTINGS_DEFAULTS + (uint32_t)entry * SETTINGS_ENTRY_BYTES);
        for (int bit = 0; bit < SETTINGS_FIELDS_PER_ENTRY; bit++, record += 2)
            wr16(image + record, (flags >> bit) & 1 ? value : 0);
    }
}

/* $194E6: the mouse buttons if any is down, else 2 for Return / Enter, 1 for Tab, else 0 */
uint32_t poll_select_input(uint8_t *image)
{
    /* volatile: the IKBD interrupt writes these, and wait_select_released spins on this function */
    const volatile uint8_t *buttons = image + MOUSE_BUTTONS, *last_key = image + LAST_KEY;
    if (*buttons)
        return *buttons;
    uint8_t key = *last_key;
    if (key == SCANCODE_RETURN || key == SCANCODE_ENTER)
        return 2;
    return key == SCANCODE_TAB ? 1 : 0;
}

/* $1937E: the mouse (x, y) at a board edge asks for a one-hex scroll that way, if the view can move;
 * the first EDGE_SCROLL_WAIT polls at an edge only count (and cancel the request), and leaving the
 * edges resets the count. Returns 1 when a scroll is asked for. */
int16_t edge_scroll(uint8_t *image, int16_t x, int16_t y)
{
    int16_t moved = 0;
    x = (int16_t)(x - be16(image + BOARD_SCROLL_X));
    y = (int16_t)(y - be16(image + BOARD_SCROLL_Y));
    int16_t row = (int16_t)be16(image + VIEW_ROW), col = (int16_t)be16(image + VIEW_COL);
    if (x > EDGE_RIGHT && row < VIEW_MAX_ROW) {
        wr16(image + SCROLL_ROWS, 1);
        moved = 1;
    }
    if (x < EDGE_NEAR && row > 0) {
        wr16(image + SCROLL_ROWS, 0xffff);
        moved = 1;
    }
    if (y > EDGE_BOTTOM && col < VIEW_MAX_COL) {
        wr16(image + SCROLL_COLS, 1);
        moved = 1;
    }
    if (y < EDGE_NEAR && col > 0) {
        wr16(image + SCROLL_COLS, 0xffff);
        moved = 1;
    }
    if (!moved)
        wr16(image + EDGE_SCROLL_DELAY, 0);
    int16_t delay = (int16_t)be16(image + EDGE_SCROLL_DELAY);
    if (delay <= EDGE_SCROLL_WAIT) {
        wr16(image + EDGE_SCROLL_DELAY, (uint16_t)(delay + 1));
        moved = 0;
        wr16(image + SCROLL_ROWS, 0);
        wr16(image + SCROLL_COLS, 0);
    }
    return moved;
}

/* $1951E: until neither a mouse button nor Return / Tab is down (the low word of the poll, as tst.w) */
void wait_select_released(uint8_t *image)
{
    while ((uint16_t)poll_select_input(image))
        ;
}

/* poll_select_input's first read (`tst.b MOUSE_BUTTONS`), the wait site wait_for_press's clock is keyed to */
#define SELECT_POLL_PC      0x194eau

/* one poll_select_input as one iteration of a wait on the interrupt-written input bytes (sched.h); 0 once the
 * kit's cap is spent -- the case is void then -- else 1 with the poll's low word in *pressed */
int select_poll(uint8_t *image, uint16_t *pressed)
{
    uint16_t unused;
    if (!sched_poll16(image, MOUSE_BUTTONS, SELECT_POLL_PC, &unused))
        return 0;
    *pressed = (uint16_t)poll_select_input(image);
    return 1;
}

/* wait_select_released as scheduled-write polls: poll_select_input, each poll counted at its site, until nothing is
 * down; 0 when the kit's cap ran out (the case is void) */
int select_released_polled(uint8_t *image)
{
    uint16_t pressed;
    do
        if (!select_poll(image, &pressed))
            return 0;
    while (pressed);
    return 1;
}

/* $1952E: until nothing is down (poll_select_input), then until something is */
void wait_for_press(uint8_t *image)
{
    uint16_t pressed;
    do
        if (!select_poll(image, &pressed))
            return;
    while (pressed);
    do
        if (!select_poll(image, &pressed))
            return;
    while (!pressed);
}

/* $19546: until no mouse button and no key is down (volatile: the IKBD interrupt writes both) */
void wait_input_released(uint8_t *image)
{
    const volatile uint8_t *buttons = image + MOUSE_BUTTONS, *last_key = image + LAST_KEY;
    while (*buttons || *last_key)
        ;
}

/* wait_input_released as scheduled-write polls of its two reads (INPUT_BUTTONS_WAIT_PC / INPUT_KEY_WAIT_PC): until no
 * mouse button, then no key (a key down starts it over); 0 when the kit's cap ran out (the case is void) */
int input_released_polled(uint8_t *image)
{
    do
        if (!sched_wait8(image, MOUSE_BUTTONS, 0, INPUT_BUTTONS_WAIT_PC))
            return 0;
    while (sched_poll8(image, LAST_KEY, INPUT_KEY_WAIT_PC));
    return 1;
}

/* $192EC: supervisor mode in the original (it writes a system variable) */
void disable_keyclick_sv(uint8_t *image)
{
    image[CONTERM] &= (uint8_t)~CONTERM_KEYCLICK;
}

/* $19414: a whole file into `buffer`, or into a block Malloc'd for it when that is 0; the buffer, or 0 when
 * the file does not open or the read fails. The size is Fseek's to the end taken as a WORD and sign-extended
 * (the original's `ext.l`), so a file of 32 KB or more gets a wrong size. */
int32_t load_file(uint8_t *image, uint32_t name, uint32_t buffer)
{
    int16_t handle = (int16_t)gemdos_fopen(image, name, 0);
    if (handle < 0)
        return 0;
    int32_t size = (int16_t)gemdos_fseek(image, 0, handle, FSEEK_FROM_END);
    gemdos_fclose(image, handle);
    if (!buffer)
        buffer = (uint32_t)gemdos_malloc(image, (uint32_t)size);
    handle = (int16_t)gemdos_fopen(image, name, 0);
    if (handle < 0)
        return 0;
    if (gemdos_fread(image, handle, buffer, (uint32_t)size) < 0)
        return 0;
    gemdos_fclose(image, handle);
    return (int32_t)buffer;
}

/* $19600 (supervisor): the Timer C vector saved in SAVED_TIMER_C_VECTOR and timer_c_handler put in its place */
void install_timer_c_sv(uint8_t *image)
{
    mask_interrupts();
    wr32(image + SAVED_TIMER_C_VECTOR, be32(image + TIMER_C_VECTOR));
    wr32(image + TIMER_C_VECTOR, TIMER_C_HANDLER);
}

/* $19616 (supervisor): the Timer C vector put back */
void remove_timer_c_sv(uint8_t *image)
{
    mask_interrupts();
    wr32(image + TIMER_C_VECTOR, be32(image + SAVED_TIMER_C_VECTOR));
}

/* $192D4: the VT52 "cursor off" sequence to the console (Cconws) */
void hide_text_cursor(uint8_t *image)
{
    tos_cconws(image, CURSOR_OFF_SEQUENCE);
}

/* $2648C (supervisor): the Timer C vector saved in SAVED_TIMER_C_ETV and the etv_timer shim put in its place */
void install_timer_c_etv_sv(uint8_t *image)
{
    wr32(image + SAVED_TIMER_C_ETV, be32(image + TIMER_C_VECTOR));
    wr32(image + TIMER_C_VECTOR, TIMER_C_ETV_SHIM);
}

#ifndef FMP_TARGET
/* the routines etv_timer may hold whose C exists, by entry (off target the call runs the C). The game installs none:
 * TOS's own is there. set_mouse_hidden stands in for one, a routine taking one word, so a case can pin the call. */
static const struct { uint32_t entry; void (*routine)(uint8_t *image, int16_t ms); } etv_routines[] = {
    {ETV_STAND_IN, set_mouse_hidden},
};
#endif

/* $2649E (IRQ; every register kept: the stub keeps d0-d1/a0-a1, and the routine may change d2/a2 too, TOS's scratch): what
 * TOS's own Timer C handler does -- the routine in etv_timer called with
 * _timr_ms, then Timer C's in-service bit cleared (the interrupt ended). Off target only a routine whose C exists can
 * be called; any other is refused */
void timer_c_etv_shim(uint8_t *image)
{
    uint32_t routine = be32(image + ETV_TIMER);
    int16_t ms = (int16_t)be16(image + TIMR_MS);
#ifdef FMP_TARGET
    __asm__ volatile("move.w %0,-(%%sp)\n\tjsr (%1)\n\taddq.l #2,%%sp" :: "d"(ms), "a"(routine)
                     : "d0", "d1", "d2", "a0", "a1", "a2", "cc", "memory");
#else
    unsigned n = 0;
    while (n < sizeof etv_routines / sizeof etv_routines[0] && etv_routines[n].entry != routine)
        n++;
    if (n == sizeof etv_routines / sizeof etv_routines[0]) {
        os_refused(0);
        return;
    }
    etv_routines[n].routine(image, ms);
#endif
    hw_bclr8(MFP_ISRB, ISRB_TIMER_C);
}

/* $264BA (supervisor): ...and put back */
void remove_timer_c_etv_sv(uint8_t *image)
{
    wr32(image + TIMER_C_VECTOR, be32(image + SAVED_TIMER_C_ETV));
}

/* $194BE: timer_c_handler on the Timer C vector (install_timer_c_sv, by Supexec) */
void install_timer_c(uint8_t *image)
{
    SUPEXEC(image, INSTALL_TIMER_C_SV, install_timer_c_sv);
}

/* $194D2: ...and the vector put back (remove_timer_c_sv, by Supexec) */
void remove_timer_c(uint8_t *image)
{
    SUPEXEC(image, REMOVE_TIMER_C_SV, remove_timer_c_sv);
}
