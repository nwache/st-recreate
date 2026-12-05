/* The C library routines of the original (src/crt0.c). */
#ifndef FMP_CRT0_H
#define FMP_CRT0_H

#include <stdint.h>

/* crt_memmove $28DCC, the library memmove (bcopy argument order): count bytes from src to dst, a zero-extended word count;
 * backwards when dst > src, from count bytes up with the offset sign-extended (adda.w), as the
 * library does. */
void crt_memmove(uint8_t *image, uint32_t src, uint32_t dst, uint16_t count);

/* crt_memset $28DF6, the library memset(dst, count, value): count (a word, dbf-counted) bytes of value's low
 * byte. */
void crt_memset(uint8_t *image, uint32_t dst, uint16_t count, int16_t value);

#define CRT_STRCAT_LIMIT    0x7fff               /* strcat = strncat with this limit */

uint32_t crt_strncat(uint8_t *image, uint32_t dst, uint32_t src, int16_t limit);       /* $28E10 */
uint32_t crt_strcat(uint8_t *image, uint32_t dst, uint32_t src);                      /* $28E0A */
uint32_t crt_strcpy(uint8_t *image, uint32_t dst, uint32_t src);                      /* $28E34 */
uint32_t crt_strlen(uint8_t *image, uint32_t text);                                   /* $28E44 */
void crt_memswap(uint8_t *image, uint32_t a, uint32_t b, uint16_t count);             /* $28E56 */

void crt0_set_a4(uint8_t *image, uint32_t a4, uint32_t *a4_out);                      /* $28CF8 (glue) */
void crt0(uint8_t *image, uint32_t basepage);                                          /* $28CB8 */
void program_start(uint8_t *image, uint32_t basepage);                                 /* $10000 _start */

#endif
