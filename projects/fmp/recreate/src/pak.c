/* The .PAK decompressor, verified against the original on the target (make test; gen_batch12.py). Native (batch
 * 130): it works on the packed bytes, the output and the tables it is given. */
#include "pak.h"

#ifndef __m68k__   /* the portable expansion; the 68000 runs pak_expand_68k below */
/* The entry that expands `byte` inside entry `owner` (the coded stream's own bytes have no owner: every
 * entry is older): the newest entry for the byte if it is older than the owner, else the first older one
 * down its chain; 0 when there is none and the byte is a literal. */
static uint8_t entry_for(const uint8_t *tables, uint16_t high, uint8_t byte, uint8_t owner)
{
    uint8_t entry = tables[PAK_NEWEST + byte];
    if (!entry || owner > entry)
        return entry;
    do
        entry = tables[PAK_OLDER + (high | entry)];
    while (entry && entry >= owner);
    return entry;
}

/* One coded byte, expanded depth first through its entry: an entry's first byte now, its second when the
 * first is out (the original keeps them on its stack, under a {0, 0} sentinel). Returns the output's end. */
static uint8_t *expand_code(const uint8_t *tables, uint16_t high, uint8_t code, uint8_t *out)
{
    struct { uint8_t owner, byte; } pending[PAK_MAX_PENDING];
    unsigned depth = 0;
    uint8_t entry = tables[PAK_NEWEST + (high | code)];
    if (!entry) {
        *out = code;
        return out + 1;
    }
    pending[depth].owner = pending[depth].byte = 0;
    depth++;
    for (;;) {
        if (depth == PAK_MAX_PENDING)       /* only a 255-entry block nests deeper (pak.h); the original's stack
                                             * keeps growing, the C stops this byte */
            return out;
        pending[depth].owner = entry;
        pending[depth].byte = tables[PAK_RIGHT + (high | entry)];
        depth++;
        uint8_t byte = tables[PAK_LEFT + (high | entry)], owner = entry;
        while (!(entry = entry_for(tables, high, byte, owner))) {
            *out++ = byte;
            depth--;
            owner = pending[depth].owner;
            byte = pending[depth].byte;
            if (!owner)
                return out;
        }
    }
}
#endif

#ifdef __m68k__
#include <stddef.h>

/* what pak_expand_68k reads and gives back, at fixed offsets (PAK_ARG_*, which its asm names) */
struct pak_expand {
    const uint8_t *packed;
    uint8_t *out;
    uint8_t *tables;
    uint16_t count;                         /* the block's length + 1, counted down first (the original's d7) */
    uint16_t high;                          /* decode_high: the index register's high byte */
};
#define PAK_ARG_PACKED      0
#define PAK_ARG_OUT         4
#define PAK_ARG_TABLES      8
#define PAK_ARG_COUNT       12
#define PAK_ARG_HIGH        14
_Static_assert(offsetof(struct pak_expand, packed) == PAK_ARG_PACKED && offsetof(struct pak_expand, out) == PAK_ARG_OUT
               && offsetof(struct pak_expand, tables) == PAK_ARG_TABLES && offsetof(struct pak_expand, count) == PAK_ARG_COUNT
               && offsetof(struct pak_expand, high) == PAK_ARG_HIGH, "pak_expand_68k's offsets");
_Static_assert(PAK_NEWEST == 262 && PAK_OLDER == 520 && PAK_LEFT == 778 && PAK_RIGHT == 1034, "the asm's table offsets");
/* the stack a code byte may use: its {0, 0} sentinel and PAK_MAX_PENDING - 1 pairs, two 2-byte pushes each, as
 * expand_code's pending[] holds them */
#define PAK_PAIR_STACK_BYTES 4
_Static_assert(PAK_MAX_PENDING * PAK_PAIR_STACK_BYTES == 1028, "the asm's stack limit");

/* decompress_pak_data's coded stream on the 68000: the original's loop ($27722-$27796), its pending pairs on the
 * machine stack under a {0, 0} sentinel and its index registers' high bytes as they are (d0's is the block's
 * decode_high, d1's and d2's 0). GCC's code for expand_code took twice its cycles, and musique.pak alone delayed the
 * intro's music by six seconds (STATUS.md "The music's hiss"). One guard the original has not: a code byte stops where
 * expand_code stops it (PAK_MAX_PENDING), the stack put back. It saves and restores every register it uses. */
static __attribute__((noinline)) void pak_expand_68k(struct pak_expand *args)
{
    __asm__ volatile(
        "movem.l %%d2-%%d7/%%a2-%%a6,-(%%sp)\n\t"
        "move.l %0,%%a2\n\tmove.l %%a2,-(%%sp)\n\t"
        "move.l 0(%%a2),%%a0\n\tmove.l 4(%%a2),%%a1\n\tmove.l 8(%%a2),%%a5\n\t"
        "lea 262(%%a5),%%a3\n\tlea 520(%%a5),%%a4\n\tlea 1034(%%a5),%%a6\n\tlea 778(%%a5),%%a5\n\t"
        "move.w 12(%%a2),%%d7\n\tmove.w 14(%%a2),%%d0\n\tmoveq #0,%%d1\n\tmoveq #0,%%d2\n\t"
        "move.l %%sp,%%d6\n\tmove.l %%sp,%%a2\n\tsuba.w #1028,%%a2\n"          /* the frame; the push limit */
        "1:\n\tsubq.w #1,%%d7\n\tbeq.s 9f\n\t"                                    /* the next coded byte */
        "move.b (%%a0)+,%%d1\n\tmove.b %%d1,%%d0\n\ttst.b 0(%%a3,%%d0.w)\n\tbne.s 2f\n\t"
        "move.b %%d0,(%%a1)+\n\tbra.s 1b\n"                                      /* a literal */
        "2:\n\tmove.b 0(%%a3,%%d0.w),%%d0\n\tclr.l -(%%sp)\n\tbra.s 6f\n"           /* its entry, under the sentinel */
        "3:\n\tmove.b %%d1,%%d2\n\tmove.b 0(%%a3,%%d2.w),%%d5\n\tbeq.s 8f\n\t"      /* d1 a byte of owner d0 */
        "cmp.b %%d5,%%d0\n\tbhi.s 5f\n\tmove.b %%d0,%%d1\n\tmove.b %%d5,%%d0\n"
        "4:\n\tmove.b 0(%%a4,%%d0.w),%%d0\n\tbeq.s 7f\n\tcmp.b %%d1,%%d0\n\tbcs.s 6f\n\tbra.s 4b\n"   /* down the chain */
        "5:\n\tmove.b %%d5,%%d0\n"
        "6:\n\tcmpa.l %%a2,%%sp\n\tbeq.s 10f\n\t"                                 /* expand entry d0 */
        "move.b 0(%%a6,%%d0.w),%%d2\n\tmove.b %%d0,-(%%sp)\n\tmove.b %%d2,-(%%sp)\n\t"
        "move.b 0(%%a5,%%d0.w),%%d1\n\tbra.s 3b\n"
        "7:\n\tmove.b %%d2,%%d1\n"
        "8:\n\tmove.b %%d1,(%%a1)+\n\tmove.b (%%sp)+,%%d2\n\tmove.b (%%sp)+,%%d0\n\tbeq.s 1b\n\t"   /* out, then pop */
        "move.b %%d2,%%d1\n\tbra.s 3b\n"
        "10:\n\tmove.l %%d6,%%sp\n\tbra.s 1b\n"                                   /* too deep: this byte stops */
        "9:\n\tmove.l (%%sp)+,%%a2\n\tmove.l %%a0,0(%%a2)\n\tmove.l %%a1,4(%%a2)\n\t"
        "movem.l (%%sp)+,%%d2-%%d7/%%a2-%%a6"
        : : "a"(args) : "d0", "d1", "a0", "a1", "cc", "memory");
}
#endif

/* $27682 (asm): blocks until one says no more follow. A raw block copies its stream (a 0 length copies
 * 65536 bytes, the original's dbf); a coded one reads its dictionary into `tables`, links each entry to the
 * one it replaces for the same byte, then expands each coded byte. */
void decompress_pak_data(const uint8_t *packed, uint8_t *out, uint8_t *tables)
{
    do {
        /* word stores, as the original's: `tables` is even (the back screen, 256-byte aligned) */
        for (uint32_t i = 0; i < PAK_NEWEST_WORDS; i++)
            ((uint16_t *)(tables + PAK_NEWEST))[i] = 0;
        tables[PAK_COUNT] = *packed++;
        tables[PAK_MORE] = *packed++;
        tables[PAK_LENGTH + 1] = *packed++;
        tables[PAK_LENGTH] = *packed++;
        uint16_t length = (uint16_t)(tables[PAK_LENGTH] << 8 | tables[PAK_LENGTH + 1]), entries = tables[PAK_COUNT];
        if (!entries) {
            for (uint32_t n = (uint16_t)(length - 1) + 1u; n; n--)
                *out++ = *packed++;
            continue;
        }
        static const uint16_t dictionary[] = {PAK_SYMBOLS, PAK_LEFT, PAK_RIGHT};
        for (uint32_t table = 0; table < sizeof dictionary / sizeof dictionary[0]; table++)
            for (uint32_t i = 1; i <= entries; i++)
                tables[dictionary[table] + i] = *packed++;
        for (uint32_t i = 1; i <= entries; i++) {
            uint8_t *newest = tables + PAK_NEWEST + tables[PAK_SYMBOLS + i];
            tables[PAK_OLDER + i] = *newest;
            *newest = (uint8_t)i;
        }
        uint16_t decode_high = (uint16_t)((entries + 1) & PAK_INDEX_HIGH);
#ifdef __m68k__
        struct pak_expand args = {packed, out, tables, (uint16_t)(length + 1), decode_high};
        pak_expand_68k(&args);
        packed = args.packed;
        out = args.out;
#else
        for (uint16_t count = (uint16_t)(length + 1); --count;)
            out = expand_code(tables, decode_high, *packed++, out);
#endif
    } while (tables[PAK_MORE]);
}
