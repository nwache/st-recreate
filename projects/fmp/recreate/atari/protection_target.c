/* Copy protection of FULL.PRG — the TARGET-ONLY half (the check drives the floppy controller).
 *
 * copy_protection_check_sv ($260A8 → $262DC) reads track 79 of drive A, side 0, straight through the
 * DMA chip and the WD1772 floppy controller. An original disk has a protection track whose sectors
 * were written with deliberately bad CRCs; a normal copier writes good ones, so a CRC ERROR is what
 * proves the disk is an original. The check passes when
 *   1. sector 0 reads (within 3 attempts) with a CRC error and starts with "STARTER.", and
 *   2. at least 60 of sectors 1..66 read with a CRC error and carry the 24-byte signature at
 *      offsets 0, 84 and 168.
 * It always seeks back to the track the controller was on and releases the drive (flock).
 *
 * game_main does not stop on a failure: it silently clears every player's two buffer pointers, so
 * the game breaks later instead (apply_copy_protection_result, ../src/protection.c — that half is
 * plain memory and runs under the differential harness; this one cannot).
 *
 * FMP_SKIP_COPY_PROTECTION (include/fmp_config.h) makes copy_protection_check() pass without
 * touching the drive; at its default 0 the original check runs.
 *
 * Timing: the original spaces controller accesses with `moveq #$22,d7 / dbf d7` (35 iterations).
 * fdc_delay() keeps the iteration count; a compiled loop is not cycle-identical but is not shorter. */
#include <stdint.h>

#include "fmp_config.h"
#include "protection_target.h"

/* ST hardware */
#define FLOCK           ((volatile uint16_t *)0x43eL)     /* TOS: nonzero keeps the floppy VBL routine off */
#define DMA_DATA        ((volatile uint16_t *)0xff8604L)  /* FDC register or sector count, picked by DMA_MODE */
#define DMA_MODE        ((volatile uint16_t *)0xff8606L)
#define DMA_ADDR_HIGH   ((volatile uint8_t *)0xff8609L)
#define DMA_ADDR_MID    ((volatile uint8_t *)0xff860bL)
#define DMA_ADDR_LOW    ((volatile uint8_t *)0xff860dL)
#define PSG_SELECT      ((volatile uint8_t *)0xff8800L)   /* read: value of the selected register */
#define PSG_WRITE       ((volatile uint8_t *)0xff8802L)
#define MFP_GPIP        ((volatile uint8_t *)0xfffa01L)

/* DMA_MODE: which register DMA_DATA reaches */
#define SELECT_FDC_COMMAND   0x80        /* write: command, read: status */
#define SELECT_FDC_TRACK     0x82
#define SELECT_FDC_SECTOR    0x84
#define SELECT_FDC_DATA      0x86
#define SELECT_SECTOR_COUNT  0x90
#define DMA_WRITE_DIRECTION  0x100       /* set then cleared again: resets the DMA status and FIFO */

#define FDC_SEEK_VERIFY      0x14        /* type I: seek, verify, fastest step rate */
#define FDC_READ_SECTOR      0x80        /* type II: one sector */
#define FDC_STATUS_CRC_ERROR         0x08
#define FDC_STATUS_RECORD_NOT_FOUND  0x10
#define MFP_GPIP_FDC_IRQ     0x20        /* low while the controller signals completion */

#define PSG_PORT_A           14
#define PSG_DRIVE_BITS_KEEP  0xf8        /* bit 0 side (1 = side 0), bits 1/2 drive A/B select, active low */
#define PSG_DRIVE_A_SIDE_0   0x05

#define SR_IPL7  0x2700
#define SR_IPL3  0x2300

#define FDC_DELAY_ITERATIONS  0x22       /* dbf count: 0x22 + 1 passes */
#define WAIT_POLL_NOPS        7

/* The check */
#define PROTECTION_TRACK          79
#define HEADER_SECTOR             0
#define HEADER_ATTEMPTS           3
#define FIRST_SIGNATURE_SECTOR    1
#define LAST_SIGNATURE_SECTOR     66
#define SIGNATURE_SECTORS_NEEDED  60
#define SECTOR_BYTES              512
#define HEADER_LEN                8      /* "STARTER." */
#define SIGNATURE_LEN             24
#define SIGNATURE_COPIES          3
#define SIGNATURE_STRIDE          84     /* copies at offsets 0, 84, 168 */

/* $260C4. The header compared at $260AC is a separate copy of its first HEADER_LEN bytes. */
static const uint8_t PROTECTION_SIGNATURE[SIGNATURE_LEN] = {
    'S', 'T', 'A', 'R', 'T', 'E', 'R', '.',
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff,
};

/* $260DC. uint16_t keeps it word-aligned, which the DMA needs. */
static uint16_t sector_buffer[SECTOR_BYTES / 2];

#ifdef __m68k__
static uint16_t read_sr(void)
{
    uint16_t sr;
    __asm__ volatile ("move.w %%sr,%0" : "=d"(sr));
    return sr;
}

static void write_sr(uint16_t sr)
{
    __asm__ volatile ("move.w %0,%%sr" : : "d"(sr) : "memory");
}
#else  /* host builds compile this file for the tests but never run the supervisor routine */
static uint16_t read_sr(void) { return SR_IPL3; }
static void write_sr(uint16_t sr) { (void)sr; }
#endif

/* flock is the one low address here: GCC's -Warray-bounds treats anything under 4 KB as a null-pointer
 * dereference, so the pragma is scoped to this helper and the warning stays on for the rest. */
static void set_flock(uint16_t value)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
    *FLOCK = value;
#pragma GCC diagnostic pop
}

/* $26482 */
static void fdc_delay(void)
{
    for (volatile int16_t count = FDC_DELAY_ITERATIONS; count >= 0; count--) {
    }
}

static void fdc_select(uint16_t reg)
{
    *DMA_MODE = reg;
    fdc_delay();
}

static void fdc_write(uint16_t reg, uint16_t value)
{
    fdc_select(reg);
    *DMA_DATA = value;
    fdc_delay();
}

/* $26466: let the command start, then poll until the controller raises its interrupt line. */
static void fdc_wait_done(void)
{
    fdc_delay();
    do {
        for (volatile int nop = 0; nop < WAIT_POLL_NOPS; nop++) {
        }
    } while (*MFP_GPIP & MFP_GPIP_FDC_IRQ);
}

static void fdc_command(uint16_t command)
{
    fdc_select(SELECT_FDC_COMMAND);
    *DMA_DATA = command;
    fdc_wait_done();
}

/* $2645A */
static uint16_t fdc_status(void)
{
    fdc_select(SELECT_FDC_COMMAND);
    uint16_t status = *DMA_DATA;
    fdc_delay();
    return status;
}

/* $263F4: DMA one sector into sector_buffer; returns the DMA address it stopped at. */
static uint32_t read_sector(uint16_t sector)
{
    uint32_t address = (uint32_t)(uintptr_t)sector_buffer;
    *DMA_ADDR_LOW = (uint8_t)address;
    *DMA_ADDR_MID = (uint8_t)(address >> 8);
    *DMA_ADDR_HIGH = (uint8_t)(address >> 16);
    fdc_write(SELECT_FDC_SECTOR, sector);
    *DMA_MODE = SELECT_SECTOR_COUNT;
    *DMA_MODE = SELECT_SECTOR_COUNT | DMA_WRITE_DIRECTION;
    *DMA_MODE = SELECT_SECTOR_COUNT;
    fdc_delay();
    *DMA_DATA = 1;
    fdc_delay();
    fdc_command(FDC_READ_SECTOR);
    uint32_t end_high = *DMA_ADDR_HIGH;                          /* separate statements: the original */
    uint32_t end_mid = *DMA_ADDR_MID;                            /* reads high, mid, low in that order */
    uint32_t end_low = *DMA_ADDR_LOW;
    return (end_high << 16) | (end_mid << 8) | end_low;
}

/* Read `sector` and say whether it came back the way only an original disk returns it: found, a full
 * sector transferred, and a CRC error. */
static int read_protected_sector(uint16_t sector)
{
    uint32_t dma_end = read_sector(sector);
    uint16_t status = fdc_status();
    return !(status & FDC_STATUS_RECORD_NOT_FOUND)
        && dma_end == (uint32_t)(uintptr_t)sector_buffer + SECTOR_BYTES
        && (status & FDC_STATUS_CRC_ERROR);
}

static int bytes_equal(const uint8_t *a, const uint8_t *b, int len)
{
    for (int i = 0; i < len; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static int sector_has_signature(void)
{
    const uint8_t *data = (const uint8_t *)sector_buffer;
    for (int copy = 0; copy < SIGNATURE_COPIES; copy++)
        if (!bytes_equal(data + copy * SIGNATURE_STRIDE, PROTECTION_SIGNATURE, SIGNATURE_LEN))
            return 0;
    return 1;
}

static int header_sector_found(void)
{
    for (int attempt = 0; attempt < HEADER_ATTEMPTS; attempt++)
        if (read_protected_sector(HEADER_SECTOR)
            && bytes_equal((const uint8_t *)sector_buffer, PROTECTION_SIGNATURE, HEADER_LEN))
            return 1;
    return 0;
}

static int count_signature_sectors(void)
{
    int found = 0;
    for (uint16_t sector = FIRST_SIGNATURE_SECTOR; sector <= LAST_SIGNATURE_SECTOR; sector++)
        if (read_protected_sector(sector) && sector_has_signature())
            found++;
    return found;
}

long copy_protection_check_target_sv(void)
{
    long result = COPY_PROTECTION_FAIL;
    uint16_t saved_sr = read_sr();

    set_flock(0xffff);
    write_sr(SR_IPL7);
    *PSG_SELECT = PSG_PORT_A;
    *PSG_WRITE = (uint8_t)((*PSG_SELECT & PSG_DRIVE_BITS_KEEP) | PSG_DRIVE_A_SIDE_0);
    write_sr(SR_IPL3);

    fdc_select(SELECT_FDC_TRACK);
    uint16_t saved_track = *DMA_DATA;
    fdc_write(SELECT_FDC_DATA, PROTECTION_TRACK);
    fdc_command(FDC_SEEK_VERIFY);

    if (header_sector_found() && count_signature_sectors() >= SIGNATURE_SECTORS_NEEDED)
        result = COPY_PROTECTION_PASS;

    fdc_write(SELECT_FDC_DATA, saved_track);
    fdc_command(FDC_SEEK_VERIFY);
    set_flock(0);
    write_sr(saved_sr);
    return result;
}

uint16_t copy_protection_check(void)
{
#if FMP_SKIP_COPY_PROTECTION
    return COPY_PROTECTION_PASS;
#else
    return (uint16_t)xbios_supexec(copy_protection_check_target_sv);  /* game_main keeps only the low word */
#endif
}
