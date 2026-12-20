/* load_file (src/platform.c), cut out by atari/release/test_fixes_host.py, against stub GEMDOS calls: a file of
 * FILE_BYTES, its size asked with Fseek to the end. Prints the count Fread is asked for and the block Malloc'd. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "machine.h"
#include "misc.h"
#include "tos.h"

#define FILE_BYTES 40000                         /* 32 KB or more: the original's word size goes negative */
#define HANDLE     7

static uint32_t malloc_asked, read_asked;

int32_t gemdos_fopen(const char *name, int16_t mode) { (void)name; (void)mode; return HANDLE; }
int32_t gemdos_fclose(int16_t handle) { (void)handle; return 0; }
int32_t gemdos_fseek(uint32_t offset, int16_t handle, int16_t mode) { (void)offset; (void)handle; (void)mode; return FILE_BYTES; }
int32_t gemdos_malloc(uint32_t size) { malloc_asked = size; return 0x100000; }
int32_t gemdos_fread(int16_t handle, void *buffer, uint32_t count) { (void)handle; (void)buffer; read_asked = count; return 0; }

int main(void)
{
    static uint8_t buffer[FILE_BYTES];
    load_file("BIG.EMB", buffer);
    printf("read %lu\n", (unsigned long)read_asked);
    malloc_asked = 0;
    load_file("BIG.EMB", NULL);
    printf("malloc %lu\n", (unsigned long)malloc_asked);
    return 0;
}
