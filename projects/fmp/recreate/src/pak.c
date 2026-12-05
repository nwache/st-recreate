/* The .PAK decompressor, verified against the original by test/test_catalog.py (gen_batch12.py). */
#include "machine.h"
#include "pak.h"

/* The entry that expands `byte` inside entry `owner` (the coded stream's own bytes have no owner: every
 * entry is older): the newest entry for the byte if it is older than the owner, else the first older one
 * down its chain; 0 when there is none and the byte is a literal. */
static uint8_t entry_for(const uint8_t *image, uint32_t tables, uint16_t high, uint8_t byte, uint8_t owner)
{
    uint8_t entry = image[tables + PAK_NEWEST + byte];
    if (!entry || owner > entry)
        return entry;
    do
        entry = image[tables + PAK_OLDER + (high | entry)];
    while (entry && entry >= owner);
    return entry;
}

/* One coded byte, expanded depth first through its entry: an entry's first byte now, its second when the
 * first is out (the original keeps them on its stack, under a {0, 0} sentinel). Returns the output's end. */
static uint32_t expand_code(uint8_t *image, uint32_t tables, uint16_t high, uint8_t code, uint32_t out)
{
    struct { uint8_t owner, byte; } pending[PAK_MAX_PENDING];
    unsigned depth = 0;
    uint8_t entry = image[tables + PAK_NEWEST + (high | code)];
    if (!entry) {
        image[out] = code;
        return out + 1;
    }
    pending[depth].owner = pending[depth].byte = 0;
    depth++;
    for (;;) {
        if (depth == PAK_MAX_PENDING)       /* only a 255-entry block nests deeper (pak.h); the original's stack
                                             * keeps growing, the C stops this byte */
            return out;
        pending[depth].owner = entry;
        pending[depth].byte = image[tables + PAK_RIGHT + (high | entry)];
        depth++;
        uint8_t byte = image[tables + PAK_LEFT + (high | entry)], owner = entry;
        while (!(entry = entry_for(image, tables, high, byte, owner))) {
            image[out++] = byte;
            depth--;
            owner = pending[depth].owner;
            byte = pending[depth].byte;
            if (!owner)
                return out;
        }
    }
}

/* $27682 (asm): blocks until one says no more follow. A raw block copies its stream (a 0 length copies
 * 65536 bytes, the original's dbf); a coded one reads its dictionary into `tables`, links each entry to the
 * one it replaces for the same byte, then expands each coded byte. */
void decompress_pak_data(uint8_t *image, uint32_t packed, uint32_t out, uint32_t tables)
{
    do {
        for (uint32_t i = 0; i < PAK_NEWEST_WORDS; i++)
            wr16(image + tables + PAK_NEWEST + 2 * i, 0);
        image[tables + PAK_COUNT] = image[packed++];
        image[tables + PAK_MORE] = image[packed++];
        image[tables + PAK_LENGTH + 1] = image[packed++];
        image[tables + PAK_LENGTH] = image[packed++];
        uint16_t length = be16(image + tables + PAK_LENGTH), entries = image[tables + PAK_COUNT];
        if (!entries) {
            for (uint32_t n = (uint16_t)(length - 1) + 1u; n; n--)
                image[out++] = image[packed++];
            continue;
        }
        static const uint16_t dictionary[] = {PAK_SYMBOLS, PAK_LEFT, PAK_RIGHT};
        for (uint32_t table = 0; table < sizeof dictionary / sizeof dictionary[0]; table++)
            for (uint32_t i = 1; i <= entries; i++)
                image[tables + dictionary[table] + i] = image[packed++];
        for (uint32_t i = 1; i <= entries; i++) {
            uint32_t newest = tables + PAK_NEWEST + image[tables + PAK_SYMBOLS + i];
            image[tables + PAK_OLDER + i] = image[newest];
            image[newest] = (uint8_t)i;
        }
        uint16_t decode_high = (uint16_t)((entries + 1) & PAK_INDEX_HIGH);
        for (uint16_t count = (uint16_t)(length + 1); --count;)
            out = expand_code(image, tables, decode_high, image[packed++], out);
    } while (image[tables + PAK_MORE]);
}
