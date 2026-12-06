/* The kit's hardware-write and YM2149 doors (recreate_kit/include/hw.h, psg.h) for the spliced ST program. Off
 * target they ledger each store for the differential; here they are the stores themselves, on the real chips,
 * the read-modify-writes as the real instructions (hw.h, "THE READ-MODIFY-WRITE OPERATIONS"). The callers run
 * in supervisor mode, as the original's do. Addresses come in the kit's 24-bit form; the 68000 ignores the high
 * byte BUS sets. */
#include <stdint.h>

#include "hw.h"
#include "psg.h"

#define BUS(addr)           ((uint32_t)(addr) | 0xff000000u)
#define PSG_SELECT          0xff8800u           /* the YM2149's register select ... */
#define PSG_DATA            0xff8802u           /* ... and its data port */

uint8_t hw_read8(uint32_t addr)
{
    return *(volatile uint8_t *)BUS(addr);
}

uint16_t hw_read16(uint32_t addr)
{
    return *(volatile uint16_t *)BUS(addr);
}

void hw_write8(uint32_t addr, uint32_t value)
{
    *(volatile uint8_t *)BUS(addr) = (uint8_t)value;
}

void hw_write16(uint32_t addr, uint32_t value)
{
    *(volatile uint16_t *)BUS(addr) = (uint16_t)value;
}

void hw_write32(uint32_t addr, uint32_t value)
{
    *(volatile uint32_t *)BUS(addr) = value;
}

void hw_bset8(uint32_t addr, uint32_t bit)
{
    volatile uint8_t *reg = (volatile uint8_t *)BUS(addr);
    __asm__ volatile("bset %1,%0" : "+m"(*reg) : "d"(bit) : "cc");
}

void hw_bclr8(uint32_t addr, uint32_t bit)
{
    volatile uint8_t *reg = (volatile uint8_t *)BUS(addr);
    __asm__ volatile("bclr %1,%0" : "+m"(*reg) : "d"(bit) : "cc");
}

void hw_and8(uint32_t addr, uint32_t mask)
{
    volatile uint8_t *reg = (volatile uint8_t *)BUS(addr);
    __asm__ volatile("and.b %1,%0" : "+m"(*reg) : "d"((uint8_t)mask) : "cc");
}

/* select, then data, nothing between them */
void psg_port_write(unsigned reg, uint8_t value)
{
    *(volatile uint8_t *)BUS(PSG_SELECT) = (uint8_t)reg;
    *(volatile uint8_t *)BUS(PSG_DATA) = value;
}

/* select, then the value back from the select port (the kit's psg.h interface; no caller since the copy protection
 * went) */
uint8_t psg_port_read(unsigned reg)
{
    *(volatile uint8_t *)BUS(PSG_SELECT) = (uint8_t)reg;
    return *(volatile uint8_t *)BUS(PSG_SELECT);
}
