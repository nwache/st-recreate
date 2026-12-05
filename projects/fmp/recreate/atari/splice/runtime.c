/* The arithmetic helpers GCC calls for 32-bit multiply, divide and modulo on a plain 68000 (mulu/divu
 * are 16-bit there). The cross toolchain's libgcc is built for later CPUs (its default multilib uses
 * 68020 instructions), so the splice links these instead. Shift-and-add only: nothing here may make GCC
 * call a helper itself. Division by zero returns 0 / the dividend (the cores never divide by a variable
 * that can be 0).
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

static u32 divide(u32 dividend, u32 divisor, u32 *remainder)
{
    u32 quotient = 0, rest = 0;
    if (!divisor) {
        *remainder = dividend;
        return 0;
    }
    for (int bit = 31; bit >= 0; bit--) {
        rest = (rest << 1) | ((dividend >> bit) & 1);
        if (rest >= divisor) {
            rest -= divisor;
            quotient |= 1ul << bit;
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

u32 __mulsi3(u32 a, u32 b)
{
    u32 product = 0;
    for (; b; b >>= 1, a <<= 1)
        if (b & 1)
            product += a;
    return product;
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
