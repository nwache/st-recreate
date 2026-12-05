/* Copy-protection check — TARGET ONLY (it drives the floppy controller). Not part of the candidate
 * the differential harness builds: kit.mk compiles ../src/, and this directory is the ST build's. */
#ifndef FMP_PROTECTION_TARGET_H
#define FMP_PROTECTION_TARGET_H

#include "protection.h"

/* Platform layer (FULL.PRG: xbios_supexec $2791C): run `routine` in supervisor mode, return its d0. */
long xbios_supexec(long (*routine)(void));

/* $260A8 (body $262DC). Supervisor only. */
long copy_protection_check_target_sv(void);

/* game_main $10BB4..$10BCA: Supexec the check and keep the low word, as the original does.
 * Passes unconditionally when built with FMP_SKIP_COPY_PROTECTION=1 (include/fmp_config.h). */
uint16_t copy_protection_check(void);

#endif
