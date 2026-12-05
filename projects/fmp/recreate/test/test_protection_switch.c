/* Host test of FMP_SKIP_COPY_PROTECTION (../atari/protection_target.c).
 *
 * Built twice by the Makefile, with the switch at 0 and at 1. xbios_supexec is stubbed: it records the
 * call and returns a scripted d0 WITHOUT running the routine, so the floppy check itself (supervisor
 * code on ST hardware registers) is never executed here — see ../STATUS.md. game_main's reaction to
 * the result is the differential harness's (test_protection.py), not this file's. */
#include <stdio.h>
#include <stdlib.h>

#include "fmp_config.h"
#include "protection_target.h"

static int supexec_calls;
static long supexec_d0;
static long (*supexec_routine)(void);

long xbios_supexec(long (*routine)(void))
{
    supexec_calls++;
    supexec_routine = routine;
    return supexec_d0;
}

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static uint16_t run_check(long d0)
{
    supexec_calls = 0;
    supexec_routine = 0;
    supexec_d0 = d0;
    return copy_protection_check();
}

int main(void)
{
#if FMP_SKIP_COPY_PROTECTION
    CHECK(run_check(COPY_PROTECTION_FAIL) == COPY_PROTECTION_PASS);
    CHECK(supexec_calls == 0 && supexec_routine == 0);           /* the drive is never touched */
#else
    CHECK(run_check(COPY_PROTECTION_FAIL) == COPY_PROTECTION_FAIL);
    CHECK(supexec_calls == 1 && supexec_routine == copy_protection_check_target_sv);
    CHECK(run_check(COPY_PROTECTION_PASS) == COPY_PROTECTION_PASS);
    CHECK(run_check(0x10000L) == COPY_PROTECTION_PASS);         /* game_main tests the low word only */
#endif
    printf("%s: FMP_SKIP_COPY_PROTECTION=%d\n", failures ? "FAILED" : "ok", FMP_SKIP_COPY_PROTECTION);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
