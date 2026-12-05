/* Copy protection (src/protection.c, verified by the differential harness): the check, which drives the floppy
 * controller through the kit's DMA/FDC hardware group, and the part of game_main that reacts to it. The spliced
 * build runs the same check on the real controller (FMP_SKIP_COPY_PROTECTION skips it there). */
#ifndef FMP_PROTECTION_H
#define FMP_PROTECTION_H

#include <stdint.h>

#include "fmp.h"                     /* MAX_PLAYERS */

#define COPY_PROTECTION_PASS  0
#define COPY_PROTECTION_FAIL  0x22b7     /* the check's initial d0, returned unless the disk proves original */

/* game_main $10BCA..$10BF6: on a failed check (ANY nonzero word — the original's `tst.w`), clear
 * players 1..MAX_PLAYERS' two buffer pointers (PLAYER_BUFFER_378, PLAYER_BUFFER_100) instead of
 * stopping the game. */
void apply_copy_protection_result(uint8_t *image, uint16_t result);
uint32_t copy_protection_check_body(uint8_t *image);                                    /* $262DC */
uint32_t copy_protection_check_sv(uint8_t *image);                                      /* $260A8 */
#define COPY_PROTECTION_CHECK_SV FMP_ADDR(0x260a8u)   /* its entry, as game_main hands it to Supexec */

#endif
