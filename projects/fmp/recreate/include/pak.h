/* The .PAK decompressor (src/pak.c); the format is ../../tools/pak.py's. */
#ifndef FMP_PAK_H
#define FMP_PAK_H

#include <stdint.h>

/* decompress_pak_data's work area (`tables`, the back screen in the game): the block header as read, then
 * byte tables indexed by dictionary entry i = 1..count (or by byte value, PAK_NEWEST). The original indexes
 * the entry tables with a register whose high byte is left at 1 by a 255-entry block, so such a block reads
 * the tables 256 bytes on; the C keeps that index as it is (decode_high). Such a block is outside what the
 * tests pin: reading other tables as entry links, the original can loop forever, and no game file has one
 * (at most 192 entries). */
#define PAK_COUNT           0       /* byte: dictionary entries, 0 for a raw block */
#define PAK_MORE            1       /* byte: another block follows */
#define PAK_LENGTH          2       /* word: the stream's length (stored little-endian, kept big-endian here) */
#define PAK_SYMBOLS         4       /* +i: the byte entry i stands for */
#define PAK_NEWEST          262     /* +byte: the newest entry for that byte, 0 for a literal */
#define PAK_NEWEST_WORDS    129     /* ...cleared as 129 words for each block */
#define PAK_OLDER           520     /* +i: the entry for the same byte that entry i replaced */
#define PAK_LEFT            778     /* +i: the pair's first byte */
#define PAK_RIGHT           1034    /* +i: ...and second */
#define PAK_MAX_ENTRIES     255
#define PAK_MAX_PENDING     (PAK_MAX_ENTRIES + 2)   /* a {0, 0} sentinel, then entries strictly older each */
#define PAK_INDEX_HIGH      0xff00  /* the index register's high byte */

void decompress_pak_data(const uint8_t *packed, uint8_t *out, uint8_t *tables);                   /* $27682 */

#endif
