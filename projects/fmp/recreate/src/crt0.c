/* crt0 module: the C library routines, verified against the original by test/test_catalog.py (gen_batch5.py). */
#include "machine.h"
#include "crt0.h"
#include "addrs.h"
#include "players.h"
#include "sched.h"
#include "tos.h"
#include "regs.h"

/* the inherited registers' shadows (include/regs.h): here, with the start-up that loads them on the ST */
fmp_regs_t fmp_regs;

/* $28DCC */
void crt_memmove(uint8_t *image, uint32_t src, uint32_t dst, uint16_t count)
{
    if (src == dst)
        return;
    if (dst <= src) {
        for (uint32_t i = 0; i < count; i++)
            image[dst + i] = image[src + i];
    } else {
        uint32_t src_end = src + sign_ext16(count), dst_end = dst + sign_ext16(count);
        for (uint32_t i = count; i-- > 0;)
            image[--dst_end] = image[--src_end];
    }
}

/* $28DF6 */
void crt_memset(uint8_t *image, uint32_t dst, uint16_t count, int16_t value)
{
    for (; count; count--)
        image[dst++] = (uint8_t)value;
}

/* $28E10: src appended at dst's NUL, `limit` characters at most (a dbeq-counted word: limit - 1 down to -1, so
 * a limit of 0 copies up to 65536); a NUL is added only when the limit stopped the copy. Returns dst. */
uint32_t crt_strncat(uint8_t *image, uint32_t dst, uint32_t src, int16_t limit)
{
    uint32_t at = dst;
    while (image[at++])
        ;
    at--;
    uint16_t left = (uint16_t)(limit - 1);
    for (;;) {
        uint8_t ch = image[src++];
        image[at++] = ch;
        if (!ch)
            return dst;
        if (left-- == 0)
            break;
    }
    image[at] = 0;
    return dst;
}

/* $28E0A: strncat with CRT_STRCAT_LIMIT */
uint32_t crt_strcat(uint8_t *image, uint32_t dst, uint32_t src)
{
    return crt_strncat(image, dst, src, CRT_STRCAT_LIMIT);
}

/* $28E34: up to and with the NUL; returns dst */
uint32_t crt_strcpy(uint8_t *image, uint32_t dst, uint32_t src)
{
    uint32_t at = dst;
    while ((image[at++] = image[src++]) != 0)
        ;
    return dst;
}

/* $28E44: the length before the NUL */
uint32_t crt_strlen(uint8_t *image, uint32_t text)
{
    uint32_t at = text;
    while (image[at++])
        ;
    return at - text - 1;
}

/* $28E56: swaps two byte ranges, `count` bytes (a dbf-counted word) */
void crt_memswap(uint8_t *image, uint32_t a, uint32_t b, uint16_t count)
{
    for (; count; count--, a++, b++) {
        uint8_t kept = image[a];
        image[a] = image[b];
        image[b] = kept;
    }
}

/* $28CF8 (glue: a4 out): the small-data base, DATA + 0x7ffe (FMP_A4), into a4; `a4` is what it held before */
void crt0_set_a4(uint8_t *image, uint32_t a4, uint32_t *a4_out)
{
    (void)image;
    (void)a4;
    *a4_out = FMP_ADDR(FMP_A4);
}

/* ---- the start-up: _start ($10000) and crt0 ($28CB8) ---- */
#define BASEPAGE_TEXT_LEN   0x0c                 /* the basepage's section lengths (longs) */
#define BASEPAGE_DATA_LEN   0x14
#define BASEPAGE_BSS_LEN    0x1c
#define CRT0_STACK_BYTES    0x2100               /* kept past the BSS: the stack, and the basepage itself */
#define MAIN_PC             FMP_ADDR(0x1013au)   /* the cases stop at main's entry */

/* $28CB8: the program's own size -- its text, data and BSS from the basepage TOS hands it, and CRT0_STACK_BYTES --
 * the stack moved to the basepage plus that (even), the TPA shrunk to it (Mshrink), a4 set (crt0_set_a4: the C's
 * globals need none), main, then Pterm0. The C has no machine stack to move */
void crt0(uint8_t *image, uint32_t basepage)
{
    uint32_t size = be32(image + basepage + BASEPAGE_TEXT_LEN) + be32(image + basepage + BASEPAGE_DATA_LEN)
                    + be32(image + basepage + BASEPAGE_BSS_LEN) + CRT0_STACK_BYTES;
    gemdos_mshrink(image, basepage, size);
    if (sched_stop_at(MAIN_PC))
        return;
    fmp_main(image);
    tos_pterm0(image);
}

/* $10000 _start (program_start: a name the host's start-up files take): the header's branch, a jmp to crt0 */
void program_start(uint8_t *image, uint32_t basepage)
{
    crt0(image, basepage);
}
