/* The arithmetic helpers GCC calls for 32-bit multiply, divide and modulo on a plain 68000 (mulu/divu
 * are 16-bit there). The cross toolchain's libgcc is built for later CPUs (its default multilib uses
 * 68020 instructions), so the splice links these instead. Built on the 68000's 16-bit mulu / divu, as the
 * original's own runtime (lmul32 $28DA8, udivmod32 $28D58): the shift-and-add loops these were first cost five to
 * eleven times its cycles, and every 32-bit `*`, `/` and `%` in the C comes here (STATUS.md, "Speed on the ST").
 * Nothing here may make GCC call a helper itself: no `*`, `/` or `%` on longs. Division by zero returns 0 / the
 * dividend (the cores never divide by a variable that can be 0; divu would trap).
 *
 * The file is the 68000's alone: a build for a host (Linux, BSD) takes these from its own compiler.
 *
 * And memcpy / memset, which GCC calls at -Os for struct copies and array clears even under -ffreestanding.
 * A long at a time where the addresses are even (all the 68000 needs), else bytes; -fno-tree-loop-distribute-patterns
 * keeps GCC from turning the loops back into calls to themselves. */
typedef unsigned long u32;
typedef long s32;

u32 __udivsi3(u32 dividend, u32 divisor);
u32 __umodsi3(u32 dividend, u32 divisor);
s32 __divsi3(s32 dividend, s32 divisor);
s32 __modsi3(s32 dividend, s32 divisor);
u32 __mulsi3(u32 a, u32 b);
void *memcpy(void *destination, const void *source, unsigned long count);
void *memset(void *destination, int value, unsigned long count);

/* divu.w: `dividend` (its high word below `divisor`, so the quotient fits a word) by a word divisor; the
 * remainder in the high word of the result, the quotient in the low */
static inline u32 divu_word(u32 dividend, u32 divisor)
{
    __asm__("divu.w %1,%0" : "+d"(dividend) : "d"((unsigned short)divisor) : "cc");
    return dividend;
}

/* mulu.w: the low words' 32-bit product */
static inline u32 mulu_word(u32 a, u32 b)
{
    __asm__("mulu.w %1,%0" : "+d"(a) : "d"((unsigned short)b) : "cc");
    return a;
}

#define WORD_MASK 0xfffful

static u32 divide(u32 dividend, u32 divisor, u32 *remainder)
{
    if (!divisor) {
        *remainder = dividend;
        return 0;
    }
    if (divisor <= WORD_MASK) {                  /* the original's path: the high word, then the remainder:low word */
        u32 high = divu_word(dividend >> 16, divisor);
        u32 low = divu_word((high & ~WORD_MASK) | (dividend & WORD_MASK), divisor);
        *remainder = low >> 16;
        return (high << 16) | (low & WORD_MASK);
    }
    /* a divisor above a word: the quotient fits a word, so 16 restoring steps from the dividend's high word (the
     * running remainder stays below 2^31 before each shift: it holds at most the dividend's top 31 bits) */
    u32 quotient = 0, rest = dividend >> 16;
    for (int bit = 15; bit >= 0; bit--) {
        rest = (rest << 1) | ((dividend >> bit) & 1);
        quotient <<= 1;
        if (rest >= divisor) {
            rest -= divisor;
            quotient |= 1;
        }
    }
    *remainder = rest;
    return quotient;
}

u32 __udivsi3(u32 dividend, u32 divisor)
{
    u32 rest;
    return divide(dividend, divisor, &rest);
}

u32 __umodsi3(u32 dividend, u32 divisor)
{
    u32 rest;
    divide(dividend, divisor, &rest);
    return rest;
}

/* C99 semantics: the quotient truncates toward zero, the remainder takes the dividend's sign */
s32 __divsi3(s32 dividend, s32 divisor)
{
    u32 rest, quotient = divide(dividend < 0 ? -(u32)dividend : (u32)dividend,
                                divisor < 0 ? -(u32)divisor : (u32)divisor, &rest);
    return (s32)((dividend < 0) != (divisor < 0) ? -quotient : quotient);
}

s32 __modsi3(s32 dividend, s32 divisor)
{
    u32 rest;
    divide(dividend < 0 ? -(u32)dividend : (u32)dividend, divisor < 0 ? -(u32)divisor : (u32)divisor, &rest);
    return (s32)(dividend < 0 ? -rest : rest);
}

/* the low words' product, plus the two cross products' low words shifted up (the high words' product is all
 * above bit 31), as lmul32 */
u32 __mulsi3(u32 a, u32 b)
{
    return mulu_word(a, b) + ((mulu_word(a >> 16, b) + mulu_word(a, b >> 16)) << 16);
}

void *memcpy(void *destination, const void *source, unsigned long count)
{
    unsigned char *to = destination;
    const unsigned char *from = source;
    if (!(((unsigned long)to | (unsigned long)from) & 1)) {  /* both even: longs, four a turn (copy_32000_bytes) */
        u32 *long_to = (u32 *)to;
        const u32 *long_from = (const u32 *)from;
        for (; count >= 4 * sizeof(u32); count -= 4 * sizeof(u32)) {
            *long_to++ = *long_from++;
            *long_to++ = *long_from++;
            *long_to++ = *long_from++;
            *long_to++ = *long_from++;
        }
        for (; count >= sizeof(u32); count -= sizeof(u32))
            *long_to++ = *long_from++;
        to = (unsigned char *)long_to;
        from = (const unsigned char *)long_from;
    }
    while (count--)
        *to++ = *from++;
    return destination;
}

void *memset(void *destination, int value, unsigned long count)
{
    unsigned char *to = destination;
    u32 fill = (unsigned char)value;
    fill |= fill << 8;
    fill |= fill << 16;
    if (!((unsigned long)to & 1))
        for (; count >= sizeof(u32); count -= sizeof(u32), to += sizeof(u32))
            *(u32 *)to = fill;
    while (count--)
        *to++ = (unsigned char)value;
    return destination;
}
