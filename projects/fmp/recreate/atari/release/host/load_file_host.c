/* load_file (src/platform.c), cut out by atari/release/test_fixes_host.py, against stub GEMDOS calls.
 *
 * No argument: a file of FILE_BYTES, its size asked with Fseek to the end (bug 6): prints the count Fread is asked for
 * and the block Malloc'd. With an argument, one of GEMDOS's failures (bug D), loaded with no buffer given:
 *   "seek":   Fseek answers an error (negative);
 *   "malloc": Malloc answers 0 (no memory);
 *   "read":   Fread answers an error;
 * each printing "<mode>: result R, malloc M, read N at A, open handles H, freed F" -- what load_file returned (0 or
 * the block), the size Malloc was asked for (-1: not called), the count Fread was asked for and where (-1: not called),
 * the handles left open and the blocks Mfree'd. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "machine.h"
#include "misc.h"
#include "tos.h"

#define FILE_BYTES 40000                         /* 32 KB or more: the original's word size goes negative */
#define HANDLE     7
#define BLOCK      0x100000u                     /* the address Malloc answers */
#define SEEK_ERROR (-64)                         /* ERANGE: any negative GEMDOS answer would do */
#define READ_ERROR (-11)                         /* EREADF */

static long malloc_asked = -1, read_asked = -1, read_at = -1;
static int open_handles, freed, seek_fails, malloc_fails, read_fails;

int32_t gemdos_fopen(const char *name, int16_t mode) { (void)name; (void)mode; open_handles++; return HANDLE; }
int32_t gemdos_fclose(int16_t handle) { (void)handle; open_handles--; return 0; }
int32_t gemdos_fseek(uint32_t offset, int16_t handle, int16_t mode)
{
    (void)offset; (void)handle; (void)mode;
    return seek_fails ? SEEK_ERROR : FILE_BYTES;
}
int32_t gemdos_malloc(uint32_t size) { malloc_asked = (long)size; return malloc_fails ? 0 : (int32_t)BLOCK; }
int32_t gemdos_mfree(const void *block) { (void)block; freed++; return 0; }
int32_t gemdos_fread(int16_t handle, void *buffer, uint32_t count)
{
    (void)handle;
    read_asked = (long)count, read_at = (long)(uintptr_t)buffer;
    return read_fails ? READ_ERROR : (int32_t)count;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        seek_fails = !strcmp(argv[1], "seek"), malloc_fails = !strcmp(argv[1], "malloc"), read_fails = !strcmp(argv[1], "read");
        uint8_t *result = load_file("X.EMB", NULL);
        printf("%s: result %ld, malloc %ld, read %ld at %ld, open handles %d, freed %d\n", argv[1],
               (long)(uintptr_t)result, malloc_asked, read_asked, read_at, open_handles, freed);
        return 0;
    }
    static uint8_t buffer[FILE_BYTES];
    load_file("BIG.EMB", buffer);
    printf("read %lu\n", (unsigned long)read_asked);
    malloc_asked = 0;
    load_file("BIG.EMB", NULL);
    printf("malloc %lu\n", (unsigned long)malloc_asked);
    return 0;
}
