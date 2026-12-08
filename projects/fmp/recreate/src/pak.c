/* The .PAK decompressor, verified against the original on the target (make test; gen_batch12.py). Native (batch
 * 130): it works on the packed bytes, the output and the tables it is given. */
#include "pak.h"

/* The entry that expands `byte` inside entry `owner` (the coded stream's own bytes have no owner: every
 * entry is older): the newest entry for the byte if it is older than the owner, else the first older one
 * down its chain; 0 when there is none and the byte is a literal. */
static uint8_t entry_for(const uint8_t *tables, uint16_t high, uint8_t byte, uint8_t owner)
{
    uint8_t entry = tables[PAK_NEWEST + byte];
    if (!entry || owner > entry)
        return entry;
    do
        entry = tables[PAK_OLDER + (high | entry)];
    while (entry && entry >= owner);
    return entry;
}

/* One coded byte, expanded depth first through its entry: an entry's first byte now, its second when the
 * first is out (the original keeps them on its stack, under a {0, 0} sentinel). Returns the output's end. */
static uint8_t *expand_code(const uint8_t *tables, uint16_t high, uint8_t code, uint8_t *out)
{
    struct { uint8_t owner, byte; } pending[PAK_MAX_PENDING];
    unsigned depth = 0;
    uint8_t entry = tables[PAK_NEWEST + (high | code)];
    if (!entry) {
        *out = code;
        return out + 1;
    }
    pending[depth].owner = pending[depth].byte = 0;
    depth++;
    for (;;) {
        if (depth == PAK_MAX_PENDING)       /* only a 255-entry block nests deeper (pak.h); the original's stack
                                             * keeps growing, the C stops this byte */
            return out;
        pending[depth].owner = entry;
        pending[depth].byte = tables[PAK_RIGHT + (high | entry)];
        depth++;
        uint8_t byte = tables[PAK_LEFT + (high | entry)], owner = entry;
        while (!(entry = entry_for(tables, high, byte, owner))) {
            *out++ = byte;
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
void decompress_pak_data(const uint8_t *packed, uint8_t *out, uint8_t *tables)
{
    do {
        /* word stores, as the original's: `tables` is even (the back screen, 256-byte aligned) */
        for (uint32_t i = 0; i < PAK_NEWEST_WORDS; i++)
            ((uint16_t *)(tables + PAK_NEWEST))[i] = 0;
        tables[PAK_COUNT] = *packed++;
        tables[PAK_MORE] = *packed++;
        tables[PAK_LENGTH + 1] = *packed++;
        tables[PAK_LENGTH] = *packed++;
        uint16_t length = (uint16_t)(tables[PAK_LENGTH] << 8 | tables[PAK_LENGTH + 1]), entries = tables[PAK_COUNT];
        if (!entries) {
            for (uint32_t n = (uint16_t)(length - 1) + 1u; n; n--)
                *out++ = *packed++;
            continue;
        }
        static const uint16_t dictionary[] = {PAK_SYMBOLS, PAK_LEFT, PAK_RIGHT};
        for (uint32_t table = 0; table < sizeof dictionary / sizeof dictionary[0]; table++)
            for (uint32_t i = 1; i <= entries; i++)
                tables[dictionary[table] + i] = *packed++;
        for (uint32_t i = 1; i <= entries; i++) {
            uint8_t *newest = tables + PAK_NEWEST + tables[PAK_SYMBOLS + i];
            tables[PAK_OLDER + i] = *newest;
            *newest = (uint8_t)i;
        }
        uint16_t decode_high = (uint16_t)((entries + 1) & PAK_INDEX_HIGH);
        for (uint16_t count = (uint16_t)(length + 1); --count;)
            out = expand_code(tables, decode_high, *packed++, out);
    } while (tables[PAK_MORE]);
}
