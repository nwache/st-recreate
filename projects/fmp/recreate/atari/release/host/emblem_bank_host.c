/* load_emblem_bank and emblem_bank_valid (src/files.c, the release's checked *.EMB load), cut out by
 * atari/release/test_fixes_host.py, against stubs of file_size and load_file serving one file at a time: its length
 * and its first bytes (the bank's offset long, then the sprite's width in groups and height).
 *
 * Prints a line per file: "<name>: kept|refused, block <first six bytes after the call>". A refused file must leave
 * the block as it was (aa ...: the last good emblem, on the set-up screen). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "machine.h"
#include "crt0.h"
#include "misc.h"

#define BLOCK_BYTES 0x258                        /* the editor's emblem_bank */

static int32_t length;
static uint8_t header[6];
static int opens = 1;

int32_t file_size(const char *name) { (void)name; return length; }
uint8_t *load_file(const char *name, uint8_t *buffer)
{
    (void)name;
    if (!opens)
        return 0;
    memcpy(buffer, header, sizeof header);
    return buffer;
}
void crt_memmove(const uint8_t *src, uint8_t *dst, uint16_t count) { memmove(dst, src, count); }

static void try(const char *name, int32_t file_length, uint32_t offset, uint8_t groups, uint8_t rows, int file_opens)
{
    static uint8_t block[BLOCK_BYTES];
    memset(block, 0xaa, sizeof block);
    length = file_length, opens = file_opens;
    header[0] = (uint8_t)(offset >> 24), header[1] = (uint8_t)(offset >> 16);
    header[2] = (uint8_t)(offset >> 8), header[3] = (uint8_t)offset;
    header[4] = groups, header[5] = rows;
    int kept = load_emblem_bank("X.EMB", block, BLOCK_BYTES);
    printf("%s: %s, block %02x %02x %02x %02x %02x %02x\n", name, kept ? "kept" : "refused",
           block[0], block[1], block[2], block[3], block[4], block[5]);
}

int main(void)
{
    try("FLAG001 (2 x 31)", 0x222, 4, 2, 31, 1);
    try("32 rows (no game file)", 0x222, 4, 2, 32, 1);
    try("rows 29", 0x222, 4, 2, 29, 1);
    try("rows 28", 0x222, 4, 2, 28, 1);
    try("rows 33", 0x222, 4, 2, 33, 1);
    try("3 groups", 0x222, 4, 3, 31, 1);
    try("offset 8", 0x222, 8, 2, 31, 1);
    try("as long as the block", BLOCK_BYTES, 4, 2, 31, 1);
    try("short for its rows", 4 + 2 + 2 * 31 * 8 - 1, 4, 2, 31, 1);
    try("one byte longer", BLOCK_BYTES + 1, 4, 2, 31, 1);
    try("empty", 0, 4, 2, 31, 1);
    try("missing", -33, 4, 2, 31, 1);
    try("will not open", 0x222, 4, 2, 31, 0);
    return 0;
}
