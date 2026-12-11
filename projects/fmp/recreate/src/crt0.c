/* crt0 module: the C library routines and the start-up, verified against the original on the target (make test;
 * gen_batch5.py and the start-up's batches). Native (batch 134): real pointers, no image. */
#include "machine.h"
#include "crt0.h"
#include "addrs.h"
#include "players.h"
#include "sched.h"
#include "tos.h"
#include "regs.h"
#include "world_state.h"

/* the inherited registers' shadows (include/regs.h): here, with the start-up that loads them on the ST */
fmp_regs_t fmp_regs;

/* $28DCC: `count` bytes from src to dst (bcopy's argument order); backwards when dst lies above src, from count bytes up
 * with the offset sign-extended (adda.w), as the library does. The addresses compare as the 68000's unsigned longs. */
void crt_memmove(const uint8_t *src, uint8_t *dst, uint16_t count)
{
    if (src == dst)
        return;
    if (ADDRESS_OF(dst) <= ADDRESS_OF(src)) {
        for (uint32_t i = 0; i < count; i++)
            dst[i] = src[i];
    } else {
        const uint8_t *src_end = src + (int32_t)sign_ext16(count);
        uint8_t *dst_end = dst + (int32_t)sign_ext16(count);
        for (uint32_t i = count; i-- > 0;)
            *--dst_end = *--src_end;
    }
}

/* $28DF6 */
void crt_memset(uint8_t *dst, uint16_t count, int16_t value)
{
    for (; count; count--)
        *dst++ = (uint8_t)value;
}

/* $28E10: src appended at dst's NUL, `limit` characters at most (a dbeq-counted word: limit - 1 down to -1, so
 * a limit of 0 copies up to 65536); a NUL is added only when the limit stopped the copy. Returns dst. */
char *crt_strncat(char *dst, const char *src, int16_t limit)
{
    char *at = dst;
    while (*at++)
        ;
    at--;
    uint16_t left = (uint16_t)(limit - 1);
    for (;;) {
        char ch = *src++;
        *at++ = ch;
        if (!ch)
            return dst;
        if (left-- == 0)
            break;
    }
    *at = 0;
    return dst;
}

/* $28E0A: strncat with CRT_STRCAT_LIMIT */
char *crt_strcat(char *dst, const char *src)
{
    return crt_strncat(dst, src, CRT_STRCAT_LIMIT);
}

/* $28E34: up to and with the NUL; returns dst */
char *crt_strcpy(char *dst, const char *src)
{
    char *at = dst;
    while ((*at++ = *src++) != 0)
        ;
    return dst;
}

/* $28E44: the length before the NUL */
uint32_t crt_strlen(const char *text)
{
    const char *at = text;
    while (*at++)
        ;
    return (uint32_t)(at - text - 1);
}

/* $28E56: swaps two byte ranges, `count` bytes (a dbf-counted word) */
void crt_memswap(uint8_t *a, uint8_t *b, uint16_t count)
{
    for (; count; count--, a++, b++) {
        uint8_t kept = *a;
        *a = *b;
        *b = kept;
    }
}

/* $28CF8 (glue: a4 out): the small-data base, DATA + 0x7ffe (FMP_A4), into a4; `a4` is what it held before */
void crt0_set_a4(uint32_t a4, uint32_t *a4_out)
{
    (void)a4;
#ifdef FMP_PINNED
    *a4_out = FMP_ADDR(FMP_A4);
#else
    *a4_out = 0;                                 /* the release build has no original data: nothing reads a4 */
#endif
}

/* ---- the start-up: _start ($10000) and crt0 ($28CB8) ---- */
#define BASEPAGE_TEXT_LEN   0x0c                 /* the basepage's section lengths (longs) */
#define BASEPAGE_DATA_LEN   0x14
#define BASEPAGE_BSS_LEN    0x1c
#define CRT0_STACK_BYTES    0x2100               /* kept past the BSS: the stack, and the basepage itself */
#define MAIN_PC             0x1013au             /* the cases stop at main's entry */

/* $28CB8: the program's own size -- its text, data and BSS from the basepage TOS hands it, and CRT0_STACK_BYTES --
 * the stack moved to the basepage plus that (even), the TPA shrunk to it (Mshrink), a4 set (crt0_set_a4: the C's
 * globals need none), main, then Pterm0. The C has no machine stack to move */
void crt0(const uint8_t *basepage)
{
    uint32_t size = be32(basepage + BASEPAGE_TEXT_LEN) + be32(basepage + BASEPAGE_DATA_LEN) + be32(basepage + BASEPAGE_BSS_LEN)
                    + CRT0_STACK_BYTES;
    gemdos_mshrink(basepage, size);
    if (sched_stop_at(MAIN_PC))
        return;
    fmp_main();
    tos_pterm0();
}

/* $10000 _start (program_start: `_start` is the toolchain's start-up name): the header's branch, a jmp to crt0 */
void program_start(const uint8_t *basepage)
{
    crt0(basepage);
}
