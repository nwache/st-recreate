/* Movement-cost maps (src/pathfind.c): one signed word per hex at col * 48 + row * 2. */
#ifndef FMP_PATHFIND_H
#define FMP_PATHFIND_H

#include <stdint.h>

#include "fmp.h"

#define COST_UNREACHED      32000
#define COST_COLUMN_BYTES   (BOARD_ROWS * 2)

/* ---- the move graph: up to six neighbour hex indices per hex, the hex's list from hex * 6 to list_end[hex] ---- */
#define GRAPH_SLOTS         6                    /* neighbours per hex */
#define NEIGHBOUR_DELTAS_ODD  FMP_ADDR(0x28fa6u) /* word per direction: the neighbour's hex index - the hex's, odd column */
#define NEIGHBOUR_DELTAS_EVEN FMP_ADDR(0x28fb2u) /* ...even column */
#define PATH_SEARCH_BUSY    FMP_ADDR(0x2b156u)   /* word: 1 while path_search runs */
#define BUILD_GRAPH_BUSY    FMP_ADDR(0x2b158u)   /* word: 1 while build_move_graph runs */
#define UPDATE_GRAPH_BUSY   FMP_ADDR(0x2b15eu)   /* word: 1 while update_move_graph_around runs */
#define PATH_QUEUE_PTR      FMP_ADDR(0x2b12au)   /* pointer to path_search's queue, a word per hex */
#define FROM_UNREACHED      0x8300               /* path_search's from_map: no hex led here (negative) */
#define PATH_COST_MAP_PTR   FMP_ADDR(0x2b12eu)   /* pointer: the AI's path_search cost map */
#define PATH_FROM_MAP_PTR   FMP_ADDR(0x2b132u)   /* pointer: ...and its from map */
#define PATH_MAP_3_PTR      FMP_ADDR(0x2b136u)   /* pointer: two more word-per-hex maps (not yet named) */
#define PATH_MAP_4_PTR      FMP_ADDR(0x2b13au)
#define PATH_MAP_BYTES      (BOARD_HEXES * 2)    /* a word per hex */
#define LIST_END_MAPS       6                    /* AI_GRAPH_LIST_ENDS' three, then the three at $2B14A (read at $21810) */
#define LIST_END_MAP_BYTES  (BOARD_HEXES * 2 + 2)
void alloc_path_maps(uint8_t *image);                                                  /* $163BC */

void path_search(uint8_t *image, uint32_t cost_map, uint32_t from_map, int16_t start, uint32_t list_end,
                 uint32_t neighbours);                                                /* $16474 */
int16_t build_move_graph(uint8_t *image, int16_t block_mask, uint32_t list_end, uint32_t neighbours);  /* $165A4 */
void update_move_graph_around(uint8_t *image, int16_t col, int16_t row, int16_t block_mask, uint32_t list_end,
                              uint32_t neighbours);                                   /* $16634 */
int16_t min_cost_hex(uint8_t *image, uint32_t cost_map, uint32_t hexes, uint32_t best_out);   /* $1655A */

#endif
