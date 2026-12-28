/* The kit's waits and case stops (recreate_kit/include/sched.h) in the release program, which no harness watches: each poll
 * is its read and a case's stop never comes, inlined, where the pinned builds call sched_target.c and ring its doorbell.
 * Found before the kit's by the release's -I order (atari/release/release.py). */
#ifndef FMP_RELEASE_SCHED_H
#define FMP_RELEASE_SCHED_H

#include <stdint.h>

static inline uint8_t sched_poll8(uint8_t *image, uint32_t addr, uint32_t site_pc)
{
    (void)site_pc;
    return *(volatile uint8_t *)(image + addr);
}

static inline int sched_wait8(uint8_t *image, uint32_t addr, uint8_t until, uint32_t site_pc)
{
    while (sched_poll8(image, addr, site_pc) != until)
        ;
    return 1;
}

static inline int sched_poll16(uint8_t *image, uint32_t addr, uint32_t site_pc, uint16_t *seen)
{
    (void)site_pc;
    *seen = *(volatile uint16_t *)(image + addr);
    return 1;
}

static inline int sched_poll32(uint8_t *image, uint32_t addr, uint32_t site_pc, uint32_t *seen)
{
    (void)site_pc;
    *seen = *(volatile uint32_t *)(image + addr);
    return 1;
}

static inline int sched_stop_at(uint32_t entry_pc)
{
    (void)entry_pc;
    return 0;
}

#endif
