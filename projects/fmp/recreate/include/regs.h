/* THE INHERITED REGISTERS. The original compiler keeps d3-d7 across a call, so a value a caller holds in one is still
 * there in a callee that leaves it alone, and a few callees READ one before writing it: they see their caller's
 * value. atari/splice/inherited.py finds every such read in the original (a byte-level taint over its code; the reads
 * its path-blind walk finds but the values never take are its NEVER_INHERITED list). Three remain, all words:
 *
 *   d4  the overview's first redraw flag (overview_screen): human_turn_loop's and human_deploy's pointer x
 *       (mouse_x + board_scroll_x), turn_landing's last site, at first game_main's num_players + 1
 *   d5  sort_unit_list's last index when the list is empty: show_unit_info's dy
 *   d6  the take-off marker's orientation (astronef_take_off): play_turn's tide-rose flag on a turn the tide
 *       changes, else main_menu's choice
 *
 * The C keeps a SHADOW of d4-d7. A reader takes its value from the shadow; a function whose original sets the
 * register sets the shadow at the same point (reg_word for a .w write, a whole store for moveq / .l) and puts the
 * caller's back when it returns, as the original's movem does. On the ST the start stub loads the shadows from the
 * CPU's registers (atari/splice/splice.py), so TOS's values reach the C; so does the stub of every function that can
 * reach a read, which also puts the C's shadows back on return. Off target the harness enters the original with
 * these registers 0, and the shadows start 0. */
#ifndef FMP_REGS_H
#define FMP_REGS_H

#include <stdint.h>

/* the order is the stubs' movem.l %d4-%d7 */
typedef struct {
    uint32_t d4, d5, d6, d7;
} fmp_regs_t;

extern fmp_regs_t fmp_regs;

/* a `move.w <value>,dN`: the low word replaced, the high word kept */
static inline void reg_word(uint32_t *reg, int16_t value)
{
    *reg = (*reg & 0xffff0000u) | (uint16_t)value;
}

/* the register's low word, as a `move.w dN,...` reads it */
static inline int16_t reg_low(uint32_t reg)
{
    return (int16_t)(uint16_t)reg;
}

/* a call the original makes with `value` in the register's low word (a callee down the line reads it): the shadow
 * set for the call, the caller's put back after it -- what the caller's own movem keeps for its caller */
#define CALL_WITH_REG_WORD(reg, value, call)    \
    do {                                        \
        uint32_t reg_saved_ = (reg);            \
        reg_word(&(reg), (int16_t)(value));     \
        call;                                   \
        (reg) = reg_saved_;                     \
    } while (0)

/* a function whose original saves the register (its movem) and sets it: the caller's put back however it returns */
#define KEEPING_REG(reg, call)                  \
    do {                                        \
        uint32_t reg_kept_ = (reg);             \
        call;                                   \
        (reg) = reg_kept_;                      \
    } while (0)

#endif
