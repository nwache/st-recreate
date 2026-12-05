/* The candidate's side of a DECLARED call (os.h, "DECLARED CALLS"): the declaration harness.arm_candidate installs
 * before every candidate run, read back by os_declared_call. oracle/shim.c keeps the oracle's own instance; both set
 * and match through os.h's os_declaration_set / os_declaration_match. */
#include <stdint.h>

#include "os.h"

static os_declaration_t g_declaration;

void g_declare_call(uint32_t on, uint32_t trap, uint32_t function, uint32_t words, int32_t result) {
    os_declaration_set(&g_declaration, on, trap, function, words, result);
}

int os_declared_lookup(uint16_t trap, uint16_t function, uint32_t *words, int32_t *result) {
    return os_declaration_match(&g_declaration, trap, function, words, result);
}
