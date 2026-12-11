/* The kit's scheduled-write waits (recreate_kit/include/sched.h) for the spliced ST program. Off target they
 * count polls against a case's schedule and give up at a cap; here the interrupt really writes the byte, so a
 * wait spins on the address itself, without a cap, and every poll succeeds. `image` is the kit's API's base (sched.h):
 * the C passes LOW_MEMORY, 0, and real addresses.
 *
 * THE DOORBELL. Each poll first stores the original PC of its wait site in fmp_sched_doorbell, and a case's stop
 * the entry it names. On the ST that is a store nobody reads. On Musashi (test_splice.py) the oracle is told the
 * doorbell's address and takes each store as an arrival at that PC (emu.run's `doorbell`): the C runs away from
 * the original's instructions, and this is how a case's schedule, its sites' counts and its stop reach it. A wait
 * site and a stop are Ghidra addresses (the cores pass them unrelocated); ring relocates them. */
#include <stdint.h>

#include "addrs.h"
#include "sched.h"

volatile uint32_t fmp_sched_doorbell;

/* the doorbell takes the original's PC, relocated: the pinned build alone has the original's map (addrs.h); the
 * release build rings nothing */
static void ring(uint32_t ghidra_pc)
{
#ifdef FMP_PINNED
    fmp_sched_doorbell = FMP_ADDR(ghidra_pc);
#else
    (void)ghidra_pc;
#endif
}

uint8_t sched_poll8(uint8_t *image, uint32_t addr, uint32_t site_pc)
{
    ring(site_pc);
    return *(volatile uint8_t *)(image + addr);
}

int sched_wait8(uint8_t *image, uint32_t addr, uint8_t until, uint32_t site_pc)
{
    while (sched_poll8(image, addr, site_pc) != until)
        ;
    return 1;
}

int sched_poll16(uint8_t *image, uint32_t addr, uint32_t site_pc, uint16_t *seen)
{
    ring(site_pc);
    *seen = *(volatile uint16_t *)(image + addr);
    return 1;
}

int sched_poll32(uint8_t *image, uint32_t addr, uint32_t site_pc, uint32_t *seen)
{
    ring(site_pc);
    *seen = *(volatile uint32_t *)(image + addr);
    return 1;
}

/* a case's own stop is a harness checkpoint: the real program never stops there (on Musashi the oracle ends the
 * run at the ring when the PC is the case's stop, so the 0 is never acted on there either) */
int sched_stop_at(uint32_t entry_pc)
{
    ring(entry_pc);
    return 0;
}
