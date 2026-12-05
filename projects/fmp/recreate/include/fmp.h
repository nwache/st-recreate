/* The game's shared data model: the board, the unit records and the globals the reconstructed functions
 * read, named as in ../../names.txt. Every address inside the program goes through FMP_ADDR (addrs.h)
 * so the spliced ST build can relocate it. */
#ifndef FMP_FMP_H
#define FMP_FMP_H

#include <stdint.h>

#include "addrs.h"
#include "machine.h"

/* ---- the board: 37 columns x 24 rows of hexes, column-major; odd columns sit half a hex lower ---- */
#define BOARD_COLS          37
#define BOARD_ROWS          24
#define BOARD_HEXES         (BOARD_COLS * BOARD_ROWS)
#define MAX_PLAYERS         4           /* per-player arrays are indexed 1..MAX_PLAYERS; slot 0 is unused */
#define HEX_FLAG_BYTES      2           /* hex_flags: a word per hex */

/* ---- the unit table: 16-byte records, index 1..84 (0 is scratch) ---- */
#define UNIT_RECORD_SHIFT   4
#define UNIT_COUNT          0x55        /* records 0..84 */
#define UNIT_OWNER          0           /* player 1-4, 0 = none (in the reserve, or gone) */
#define UNIT_SLOT           1           /* the owner's slot (the original owner of a captured unit) */
#define UNIT_TYPE           2
#define UNIT_SHOTS          3
#define UNIT_FLAGS          4
#define UNIT_FACING         5
#define UNIT_COL            6
#define UNIT_ROW            7
#define UNIT_COL2           8           /* a barge's second hex */
#define UNIT_ROW2           9
#define UNIT_TRANSPORTER    0xa         /* word: the unit carrying this one */
#define UNIT_CARGO          0xc         /* 4 bytes: unit numbers, or ore items >= ORE_FIRST */
#define CARGO_SLOTS         4
#define ORE_FIRST           0xf0        /* an item number at or above this is ore, not a unit */

enum unit_type { TANK = 1, SUPER_TANK, BOAT, TURRET, CRAB, BARGE, LAYER, PONTOON, ASTRONEF };

#define FLAG_STUCK          0x01
#define FLAG_FREE           0x02
#define FLAG_CARRIED        0x04
#define FLAG_DESTROYED      0x10
#define FLAG_REBUILDABLE    0x20

/* ---- globals (Ghidra addresses) ---- */
#define UNIT_TABLE_PTR      FMP_ADDR(0x2a940u)   /* pointer to record 0 */
#define UNIT_FIRST_PTR      FMP_ADDR(0x2a944u)   /* pointer to record 1 */
#define UNIT_MAP_PTR        FMP_ADDR(0x2ac16u)   /* pointer to a byte per hex: the unit (or ore item) on it */
#define HEX_FLAGS_PTR       FMP_ADDR(0x2ac1au)   /* pointer to a word per hex */
#define PONTOON_MAP_PTR     FMP_ADDR(0x2ac1eu)
#define VIEW_ROW            FMP_ADDR(0x2ab6cu)   /* word: the board view's first row */
#define VIEW_COL            FMP_ADDR(0x2ab6eu)   /* word: ...and first column */
#define CURRENT_PLAYER      FMP_ADDR(0x2ab74u)
#define NUM_PLAYERS         FMP_ADDR(0x2abd4u)
#define ACTION_POINTS       FMP_ADDR(0x2ac12u)
#define TERRAIN_CLASSES     FMP_ADDR(0x28fdeu)   /* byte per terrain value: 0 land, 1 sea, 3 mountain, 4 reef ... */

/* the image address of unit record `unit_no` (the original's `ext.l; lsl.l #4; add.l unit_table`) */
static inline uint32_t unit_record(const uint8_t *image, int16_t unit_no)
{
    return be32(image + UNIT_TABLE_PTR) + (uint32_t)((int32_t)unit_no << UNIT_RECORD_SHIFT);
}

#endif
