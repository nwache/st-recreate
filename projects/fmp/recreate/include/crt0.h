/* The C library routines of the original and its start-up (src/crt0.c; native since batch 134). */
#ifndef FMP_CRT0_H
#define FMP_CRT0_H

#include <stdint.h>

#include "world_state.h"

/* crt_memmove $28DCC, the library memmove (bcopy argument order): count bytes from src to dst, a zero-extended word count;
 * backwards when dst > src, from count bytes up with the offset sign-extended (adda.w), as the
 * library does. */
void crt_memmove(const uint8_t *src, uint8_t *dst, uint16_t count);

/* crt_memset $28DF6, the library memset(dst, count, value): count (a word, dbf-counted) bytes of value's low
 * byte. */
void crt_memset(uint8_t *dst, uint16_t count, int16_t value);

#define CRT_STRCAT_LIMIT    0x7fff               /* strcat = strncat with this limit */

char *crt_strncat(char *dst, const char *src, int16_t limit);                         /* $28E10 */
char *crt_strcat(char *dst, const char *src);                                          /* $28E0A */
char *crt_strcpy(char *dst, const char *src);                                          /* $28E34 */
uint32_t crt_strlen(const char *text);                                                 /* $28E44 */
void crt_memswap(uint8_t *a, uint8_t *b, uint16_t count);                              /* $28E56 */

void crt0_set_a4(uint32_t a4, uint32_t *a4_out);                                       /* $28CF8 (glue) */
void crt0(const uint8_t *basepage);                                                    /* $28CB8 */
void program_start(const uint8_t *basepage);                                           /* $10000 _start */

#endif
