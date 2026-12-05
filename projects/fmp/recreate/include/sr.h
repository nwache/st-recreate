/* The 68000's status register, for the supervisor code that sets the interrupt mask (the trap #5 handler, the copy
 * protection). On target a `move` to or from SR; off target the harness has no interrupts to mask, and the moves have
 * no effect the differential compares. */
#ifndef FMP_SR_H
#define FMP_SR_H

#include <stdint.h>

#define SR_IPL7             0x2700               /* supervisor, every interrupt masked */
#define SR_IPL3             0x2300               /* supervisor, the VBL (4) and the MFP (6) let through */

#ifdef FMP_TARGET
static inline uint16_t sr_read(void)
{
    uint16_t sr;
    __asm__ volatile("move.w %%sr,%0" : "=d"(sr));
    return sr;
}

static inline void sr_write(uint16_t sr)
{
    __asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "cc", "memory");
}
#else
static inline uint16_t sr_read(void)
{
    return SR_IPL3;
}

static inline void sr_write(uint16_t sr)
{
    (void)sr;
}
#endif

#endif
