/* The copy protection: game_main's reaction to the check (verified by test/test_protection.py), and the check
 * itself -- it drives the floppy controller, through the kit's DMA/FDC hardware group and declared sequences
 * (batch 114); the spliced FULL.PRG runs it on the real controller (atari/splice/hw_target.c). Built with
 * -DFMP_SKIP_COPY_PROTECTION=1 (include/fmp_config.h) the spliced check passes without touching the drive, so the
 * program runs from a plain copy. ../atari/protection_target.c is an earlier target-only port, kept for its switch test. */
#include "addrs.h"
#include "machine.h"
#include "protection.h"
#include "misc.h"
#include "hw.h"
#include "psg.h"
#include "sr.h"
#include "fmp_config.h"

#define POINTER_BYTES 4

/* $10BCA..$10BF6 */
void apply_copy_protection_result(uint8_t *image, uint16_t result)
{
    if (result == COPY_PROTECTION_PASS)
        return;
    for (uint32_t player = 1; player <= MAX_PLAYERS; player++) {
        wr32(image + PLAYER_BUFFER_378 + player * POINTER_BYTES, 0);
        wr32(image + PLAYER_BUFFER_100 + player * POINTER_BYTES, 0);
    }
}

/* ---- copy_protection_check_body ($262DC): the check itself, under the kit's DMA/FDC hardware group ---- */
#define FLOCK               0x43eu               /* TOS system variable (word): nonzero keeps its floppy VBL routine off */
#define FLOCK_HELD          0xffff
#define PSG_PORT_A          14                   /* the YM2149's port A: drive and side select, active low */
#define PSG_DRIVE_BITS_KEEP 0xf8                 /* everything but bit 0 (side) and bits 1/2 (drives A/B) */
#define PSG_DRIVE_A_SIDE_0  0x05                 /* side 0 (bit 0 set), drive A selected (bit 1 clear), drive B off */
#define FDC_SEEK_VERIFY     0x14                 /* type I command: seek with verify, the fastest step rate */
#define PROTECTION_TRACK    79
#define HEADER_SECTOR       0                    /* first sector 0, up to HEADER_ATTEMPTS reads ... */
#define HEADER_ATTEMPTS     3
#define LAST_SIGNED_SECTOR  0x42                 /* ... then sectors 1..0x42, each counted when it carries the signature */
#define SIGNED_SECTORS_NEEDED 0x3c
#define SECTOR_BYTES        0x200
#define PROTECTION_HEADER   FMP_ADDR(0x260acu)   /* 2 longs: "STARTER." */
#define PROTECTION_SIGNATURE FMP_ADDR(0x260c4u)  /* 6 longs, the header then 16 bytes */
#define PROTECTION_BUFFER   FMP_ADDR(0x260dcu)   /* the sector the DMA reads into */
#define HEADER_LONGS        2
#define SIGNATURE_LONGS     6
#define SIGNATURE_COPY_2    0x54                 /* the signature at offsets 0, 0x54 and 0xa8 of a signed sector */
#define SIGNATURE_COPY_3    0xa8
#define LONG_BYTES          4

/* the FDC on `track` and settled there: the data register set, then a seek with verify */
static void fdc_seek(uint8_t *image, uint16_t track)
{
    uint32_t delay;
    dma_select(image, FDC_DATA, DMA_SELECT_FDC_DATA);
    hw_write16(FDC_DATA, track);
    fdc_delay(image, &delay);
    dma_select(image, FDC_DATA, DMA_SELECT_FDC_COMMAND);
    hw_write16(FDC_DATA, FDC_SEEK_VERIFY);
    fdc_wait_done(image, &delay);
}

/* do `longs` longs at `a` equal those at `b`? */
static int longs_match(const uint8_t *image, uint32_t a, uint32_t b, uint32_t longs)
{
    for (uint32_t at = 0; at < longs * LONG_BYTES; at += LONG_BYTES)
        if (be32(image + a + at) != be32(image + b + at))
            return 0;
    return 1;
}

/* `sector` read into the buffer, and read clean of all but a CRC error: found (status bit 4 clear), the whole
 * sector transferred (the counter at the buffer's end) and its CRC wrong (bit 3) -- what an original disk's
 * protection track gives and a copy's does not */
static int read_with_crc_error(uint8_t *image, uint16_t sector)
{
    uint32_t ids[3], status[2];
    fdc_read_sector_ids(image, FDC_DATA, PROTECTION_BUFFER, sector, ids);
    fdc_force_interrupt(image, FDC_DATA, ids[0], status);
    return !(status[0] & FDC_STATUS_RECORD_NOT_FOUND) && ids[1] == PROTECTION_BUFFER + SECTOR_BYTES
           && (status[0] & FDC_STATUS_CRC_ERROR);
}

/* $262DC (entered from copy_protection_check_sv by a bra; every register but d0 kept, the interrupts masked while
 * port A changes): drive A side 0 selected, the floppy locked (flock), track 79 sought; sector 0 read until it
 * carries the header with a CRC error (HEADER_ATTEMPTS tries), then sectors 1..0x42 each counted when it carries the
 * signature three times with one; COPY_PROTECTION_PASS when 0x3c are, else COPY_PROTECTION_FAIL. The track the FDC
 * was on is sought again and the floppy unlocked either way. The status register is the caller's again at the end; port
 * A changes with every interrupt masked, then the mask is 3 (include/sr.h: on target only) */
uint32_t copy_protection_check_body(uint8_t *image)
{
#if defined(FMP_TARGET) && FMP_SKIP_COPY_PROTECTION
    (void)image;
    return COPY_PROTECTION_PASS;
#endif
    uint16_t caller_sr = sr_read();
    wr16(image + FLOCK, FLOCK_HELD);
    sr_write(SR_IPL7);
    psg_port_write(PSG_PORT_A, (uint8_t)((psg_port_read(PSG_PORT_A) & PSG_DRIVE_BITS_KEEP) | PSG_DRIVE_A_SIDE_0));
    sr_write(SR_IPL3);
    uint32_t result = COPY_PROTECTION_FAIL;
    dma_select(image, FDC_DATA, DMA_SELECT_FDC_TRACK);
    uint16_t track = hw_read16(FDC_DATA);
    fdc_seek(image, PROTECTION_TRACK);
    int header = 0;
    for (int attempt = 0; attempt < HEADER_ATTEMPTS && !header; attempt++)
        header = read_with_crc_error(image, HEADER_SECTOR) && longs_match(image, PROTECTION_HEADER, PROTECTION_BUFFER,
                                                                          HEADER_LONGS);
    if (header) {
        int signed_sectors = 0;
        /* the original compares the three copies long by long (at +0x54, +0xa8, then +0); as reads, the order
         * cannot be seen */
        for (uint16_t sector = HEADER_SECTOR + 1; sector <= LAST_SIGNED_SECTOR; sector++)
            if (read_with_crc_error(image, sector)
                && longs_match(image, PROTECTION_SIGNATURE, PROTECTION_BUFFER + SIGNATURE_COPY_2, SIGNATURE_LONGS)
                && longs_match(image, PROTECTION_SIGNATURE, PROTECTION_BUFFER + SIGNATURE_COPY_3, SIGNATURE_LONGS)
                && longs_match(image, PROTECTION_SIGNATURE, PROTECTION_BUFFER, SIGNATURE_LONGS))
                signed_sectors++;
        if (signed_sectors >= SIGNED_SECTORS_NEEDED)
            result = COPY_PROTECTION_PASS;
    }
    fdc_seek(image, track);
    wr16(image + FLOCK, 0);
    sr_write(caller_sr);
    return result;
}

/* $260A8: the Supexec'd entry -- a bra to the body */
uint32_t copy_protection_check_sv(uint8_t *image)
{
    return copy_protection_check_body(image);
}
