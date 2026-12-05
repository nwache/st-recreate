/* The 32-bit arithmetic glue, verified against the original by test/test_catalog.py (gen_batch48.py). */
#include "machine.h"
#include "arith.h"

/* $28DA8: the low 32 bits of a * b (from three 16 x 16 mulu) */
uint32_t lmul32(uint8_t *image, uint32_t a, uint32_t b)
{
    (void)image;
    return a * b;
}

/* $28D58: dividend / divisor, unsigned (two divu when the divisor fits a word, else a 16-step shift-subtract);
 * the remainder in d1 (remainder[0]) */
uint32_t udivmod32(uint8_t *image, uint32_t dividend, uint32_t divisor, uint32_t *remainder)
{
    (void)image;
    remainder[0] = dividend % divisor;
    return dividend / divisor;
}

/* $28D4E: udivmod32's quotient, d1 kept */
uint32_t udiv32(uint8_t *image, uint32_t dividend, uint32_t divisor)
{
    uint32_t remainder;
    return udivmod32(image, dividend, divisor, &remainder);
}

/* $28D42: udivmod32's remainder, d1 kept */
uint32_t umod32(uint8_t *image, uint32_t dividend, uint32_t divisor)
{
    uint32_t remainder;
    udivmod32(image, dividend, divisor, &remainder);
    return remainder;
}

/* a long's magnitude, as the original's neg.l leaves it (0x80000000 stays itself, read unsigned) */
static uint32_t magnitude(uint32_t value)
{
    return (int32_t)value < 0 ? 0u - value : value;
}

/* $28D00: dividend / divisor, signed: the magnitudes' quotient, negated when exactly one operand is negative */
uint32_t ldiv_signed(uint8_t *image, uint32_t dividend, uint32_t divisor)
{
    uint32_t quotient = udiv32(image, magnitude(dividend), magnitude(divisor));
    return ((int32_t)dividend < 0) != ((int32_t)divisor < 0) ? 0u - quotient : quotient;
}

/* $28D28: dividend % divisor, signed: the magnitudes' remainder with the dividend's sign */
uint32_t lmod_signed(uint8_t *image, uint32_t dividend, uint32_t divisor)
{
    uint32_t remainder = umod32(image, magnitude(dividend), magnitude(divisor));
    return (int32_t)dividend < 0 ? 0u - remainder : remainder;
}
