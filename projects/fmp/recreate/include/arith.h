/* The original's 32-bit arithmetic glue (register routines: d0, d1 in, d0 out), as C (src/arith.c). The ported
 * callers use C's * / % on the same operands; these pin what those operators stand for. A zero divisor traps on
 * the 68000 (divu), so no caller passes one. */
#ifndef FMP_ARITH_H
#define FMP_ARITH_H

#include <stdint.h>

uint32_t lmul32(uint8_t *image, uint32_t a, uint32_t b);                               /* $28DA8 */
uint32_t udivmod32(uint8_t *image, uint32_t dividend, uint32_t divisor, uint32_t *remainder);   /* $28D58 */
uint32_t udiv32(uint8_t *image, uint32_t dividend, uint32_t divisor);                  /* $28D4E */
uint32_t umod32(uint8_t *image, uint32_t dividend, uint32_t divisor);                  /* $28D42 */
uint32_t ldiv_signed(uint8_t *image, uint32_t dividend, uint32_t divisor);             /* $28D00 */
uint32_t lmod_signed(uint8_t *image, uint32_t dividend, uint32_t divisor);             /* $28D28 */

#endif
