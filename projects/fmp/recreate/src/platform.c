/* platform module: the settings record, the select input and its waits, the edge scroll, the file loader and the
 * Timer C hooks, verified against the original on the target (make test; gen_misc.py and the input batches). Native
 * (batch 138): its state is defined here, pinned (include/fmp_at.h), initializers FULL.PRG's; the input bytes are
 * ikbd.c's. */
#include "machine.h"
#include "fmp_at.h"
#include "misc.h"
#include "hex.h"
#include "ikbd.h"
#include "tos.h"
#include "sched.h"
#include "hw.h"
#include "cursor.h"

/* in TEXT: per settings entry, the default word (each flag bit's field gets it) and a pad word */
FMP_AT(0x162bc) const uint16_t settings_defaults[SETTINGS_ENTRIES][SETTINGS_ENTRY_WORDS] = {
    {0x0001, 0x0000}, {0x0006, 0x0000}, {0x0018, 0x0000}, {0x0060, 0x0000}, {0x0180, 0x0000}, {0x0600, 0x0000},
    {0x1800, 0x0000}, {0x6000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000},
    {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000},
    {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000}, {0x8000, 0x0000},
    {0x6000, 0x0000}, {0x1800, 0x0000}, {0x0600, 0x0000}, {0x0180, 0x0000}, {0x0060, 0x0000}, {0x0018, 0x0000},
    {0x0006, 0x0000}, {0x0001, 0x0000},
};
FMP_AT(0x29060) int16_t edge_scroll_delay;
FMP_AT(0x2a156) uint32_t saved_timer_c_etv;
FMP_AT(0x2ab50) int16_t board_scroll_y;
FMP_AT(0x2ab52) int16_t board_scroll_x;
FMP_AT(0x2aee6) int16_t scroll_cols;
FMP_AT(0x2aee8) int16_t scroll_rows;
FMP_AT(0x2b1a2) uint32_t saved_timer_c_vector;

/* $19304: 32 entries x 4 words: each word is the entry's default (its FIRST word, for all four) when that flag bit is
 * set, else 0 */
void init_settings_record(int16_t *record, int16_t flags)
{
    for (int entry = 0; entry < SETTINGS_ENTRIES; entry++) {
        uint16_t value = settings_defaults[entry][0];
        for (int bit = 0; bit < SETTINGS_FIELDS_PER_ENTRY; bit++)
            *record++ = (int16_t)((flags >> bit) & 1 ? value : 0);
    }
}

/* $194E6: the mouse buttons if any is down, else 2 for Return / Enter, 1 for Tab, else 0 (the IKBD interrupt writes
 * both bytes, volatile in ikbd.h; wait_select_released spins on this function) */
uint32_t poll_select_input(void)
{
    if (mouse_buttons)
        return mouse_buttons;
    uint8_t key = last_key;
    if (key == SCANCODE_RETURN || key == SCANCODE_ENTER)
        return 2;
    return key == SCANCODE_TAB ? 1 : 0;
}

/* $1937E: the mouse (x, y) at a board edge asks for a one-hex scroll that way, if the view can move; the first
 * EDGE_SCROLL_WAIT polls at an edge only count (and cancel the request), and leaving the edges resets the count. Returns
 * 1 when a scroll is asked for. */
int16_t edge_scroll(int16_t x, int16_t y)
{
    int16_t moved = 0;
    x = (int16_t)(x - board_scroll_x);
    y = (int16_t)(y - board_scroll_y);
    int16_t row = view_row, col = view_col;
    if (x > EDGE_RIGHT && row < VIEW_MAX_ROW) {
        scroll_rows = 1;
        moved = 1;
    }
    if (x < EDGE_NEAR && row > 0) {
        scroll_rows = -1;
        moved = 1;
    }
    if (y > EDGE_BOTTOM && col < VIEW_MAX_COL) {
        scroll_cols = 1;
        moved = 1;
    }
    if (y < EDGE_NEAR && col > 0) {
        scroll_cols = -1;
        moved = 1;
    }
    if (!moved)
        edge_scroll_delay = 0;
    int16_t delay = edge_scroll_delay;
    if (delay <= EDGE_SCROLL_WAIT) {
        edge_scroll_delay = (int16_t)(delay + 1);
        moved = 0;
        scroll_rows = 0;
        scroll_cols = 0;
    }
    return moved;
}

/* $1951E: until neither a mouse button nor Return / Tab is down (the low word of the poll, as tst.w) */
void wait_select_released(void)
{
    while ((uint16_t)poll_select_input())
        ;
}

/* poll_select_input's first read (`tst.b mouse_buttons`), the wait site wait_for_press's clock is keyed to */
#define SELECT_POLL_PC      0x194eau

/* one poll_select_input as one iteration of a wait on the interrupt-written input bytes (sched.h); 0 once the kit's cap
 * is spent -- the case is void then -- else 1 with the poll's low word in *pressed */
int select_poll(uint16_t *pressed)
{
    uint16_t unused;
    if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), SELECT_POLL_PC, &unused))
        return 0;
    *pressed = (uint16_t)poll_select_input();
    return 1;
}

/* the key byte (last_key) re-read at `site` until it is 0, the key released; 0 when the kit's cap ran out */
int key_released_polled(uint32_t site)
{
    return sched_wait8(LOW_MEMORY, ADDRESS_OF(&last_key), 0, site);
}

/* wait_select_released as scheduled-write polls: poll_select_input, each poll counted at its site, until nothing is
 * down; 0 when the kit's cap ran out (the case is void) */
int select_released_polled(void)
{
    uint16_t pressed;
    do
        if (!select_poll(&pressed))
            return 0;
    while (pressed);
    return 1;
}

/* $1952E: until nothing is down (poll_select_input), then until something is */
void wait_for_press(void)
{
    uint16_t pressed;
    do
        if (!select_poll(&pressed))
            return;
    while (pressed);
    do
        if (!select_poll(&pressed))
            return;
    while (!pressed);
}

/* $19546: until no mouse button and no key is down (both volatile: the IKBD interrupt writes them) */
void wait_input_released(void)
{
    while (mouse_buttons || last_key)
        ;
}

/* wait_input_released as scheduled-write polls of its two reads (INPUT_BUTTONS_WAIT_PC / INPUT_KEY_WAIT_PC): until no
 * mouse button, then no key (a key down starts it over); 0 when the kit's cap ran out (the case is void) */
int input_released_polled(void)
{
    do
        if (!sched_wait8(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), 0, INPUT_BUTTONS_WAIT_PC))
            return 0;
    while (sched_poll8(LOW_MEMORY, ADDRESS_OF(&last_key), INPUT_KEY_WAIT_PC));
    return 1;
}

/* $192EC: supervisor mode in the original (it writes a system variable) */
void disable_keyclick_sv(void)
{
    LOW_MEMORY[CONTERM] &= (uint8_t)~CONTERM_KEYCLICK;
}

/* $19414: a whole file into `buffer`, or into a block Malloc'd for it when that is 0; the buffer, or 0 when the file
 * does not open or the read fails. The pinned builds keep the original's: the size is Fseek's to the end taken as a
 * WORD and sign-extended (`ext.l`), so a file of 32 KB or more gets a wrong size (STATUS.md, "Known bugs fixed", 6); a
 * failed Fseek's negative answer sizes the Malloc and the read, a failed Malloc (0) has the file read over low memory,
 * and a failed read leaves the file open (D). The release keeps the whole long and answers 0 on each failure, the file
 * closed and a block it Malloc'd freed. */
uint8_t *load_file(const char *name, uint8_t *buffer)
{
    int16_t handle = (int16_t)gemdos_fopen(name, 0);
    if (handle < 0)
        return 0;
#ifdef FMP_PINNED
    int32_t size = (int16_t)gemdos_fseek(0, handle, FSEEK_FROM_END);
    gemdos_fclose(handle);
    if (!buffer)
        buffer = (uint8_t *)(uintptr_t)gemdos_malloc((uint32_t)size);
    handle = (int16_t)gemdos_fopen(name, 0);
    if (handle < 0)
        return 0;
    if (gemdos_fread(handle, buffer, (uint32_t)size) < 0)
        return 0;
    gemdos_fclose(handle);
    return buffer;
#else
    int32_t size = gemdos_fseek(0, handle, FSEEK_FROM_END);
    gemdos_fclose(handle);
    if (size < 0)
        return 0;
    uint8_t *block = buffer ? buffer : (uint8_t *)(uintptr_t)gemdos_malloc((uint32_t)size);
    if (!block)
        return 0;
    handle = (int16_t)gemdos_fopen(name, 0);
    int32_t read = handle < 0 ? -1 : gemdos_fread(handle, block, (uint32_t)size);
    if (handle >= 0)
        gemdos_fclose(handle);
    if (read >= 0)
        return block;
    if (!buffer)
        gemdos_mfree(block);
    return 0;
#endif
}

/* $19600 (supervisor): the Timer C vector saved in saved_timer_c_vector and timer_c_handler put in its place */
void install_timer_c_sv(void)
{
    mask_interrupts();
    saved_timer_c_vector = be32(LOW_MEMORY + TIMER_C_VECTOR);
    wr32(LOW_MEMORY + TIMER_C_VECTOR, TIMER_C_HANDLER);
}

/* $19616 (supervisor): the Timer C vector put back */
void remove_timer_c_sv(void)
{
    mask_interrupts();
    wr32(LOW_MEMORY + TIMER_C_VECTOR, saved_timer_c_vector);
}

/* the VT52 "cursor off" sequence, ESC f (padded to a word; terrain_classes' out-of-range values read it too) */
FMP_AT(0x2905c) const char cursor_off_sequence[CURSOR_OFF_BYTES] = "\033f";

/* $192D4: the VT52 "cursor off" sequence to the console (Cconws) */
void hide_text_cursor(void)
{
    tos_cconws(ADDRESS_OF(cursor_off_sequence));
}

/* $2648C (supervisor): the Timer C vector saved in saved_timer_c_etv and the etv_timer shim put in its place */
void install_timer_c_etv_sv(void)
{
    saved_timer_c_etv = be32(LOW_MEMORY + TIMER_C_VECTOR);
    wr32(LOW_MEMORY + TIMER_C_VECTOR, TIMER_C_ETV_SHIM);
}


/* $2649E (IRQ; every register kept: the stub keeps d0-d1/a0-a1, and the routine may change d2/a2 too, TOS's scratch): what
 * TOS's own Timer C handler does -- the routine in etv_timer called with
 * _timr_ms, then Timer C's in-service bit cleared (the interrupt ended) */
void timer_c_etv_shim(void)
{
    uint32_t routine = be32(LOW_MEMORY + ETV_TIMER);
    int16_t ms = (int16_t)be16(LOW_MEMORY + TIMR_MS);
    __asm__ volatile("move.w %0,-(%%sp)\n\tjsr (%1)\n\taddq.l #2,%%sp" :: "d"(ms), "a"(routine)
                     : "d0", "d1", "d2", "a0", "a1", "a2", "cc", "memory");
    hw_bclr8(MFP_ISRB, ISRB_TIMER_C);
}

/* $264BA (supervisor): ...and put back */
void remove_timer_c_etv_sv(void)
{
    wr32(LOW_MEMORY + TIMER_C_VECTOR, saved_timer_c_etv);
}

/* $194BE: timer_c_handler on the Timer C vector (install_timer_c_sv, by Supexec) */
void install_timer_c(void)
{
    SUPEXEC(INSTALL_TIMER_C_SV, install_timer_c_sv);
}

/* $194D2: ...and the vector put back (remove_timer_c_sv, by Supexec) */
void remove_timer_c(void)
{
    SUPEXEC(REMOVE_TIMER_C_SV, remove_timer_c_sv);
}
