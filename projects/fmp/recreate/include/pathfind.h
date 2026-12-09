/* Movement-cost maps and the move graph (src/pathfind.c): one signed word per hex at col * 48 + row * 2. Native (batch
 * 139): the pointers, deltas and busy words are defined in pathfind.c, pinned (include/fmp_at.h). */
#ifndef FMP_PATHFIND_H
#define FMP_PATHFIND_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"

#define COST_UNREACHED      32000
#define COST_COLUMN_BYTES   (BOARD_ROWS * 2)

/* ---- the move graph: up to six neighbour hex indices per hex, the hex's list from hex * 6 to list_end[hex] ---- */
#define GRAPH_SLOTS         6                    /* neighbours per hex */
extern const int16_t neighbour_deltas_odd[HEX_DIRECTIONS];    /* $28FA6: the neighbour's hex index - the hex's */
extern const int16_t neighbour_deltas_even[HEX_DIRECTIONS];   /* $28FB2: ...from an even column */
extern int16_t path_search_busy;                 /* $2B156: 1 while path_search runs */
extern int16_t build_graph_busy;                 /* $2B158: 1 while build_move_graph runs */
extern int16_t update_graph_busy;                /* $2B15E: 1 while update_move_graph_around runs */
extern int16_t *path_queue;                      /* $2B12A: path_search's queue, a word per hex */
#define FROM_UNREACHED      0x8300               /* path_search's from_map: no hex led here (negative) */
extern int16_t *path_cost_map, *path_from_map;   /* $2B12E, $2B132: the AI's path_search maps */
extern int16_t *path_map_3, *path_map_4;         /* $2B136, $2B13A: two more word-per-hex maps (not yet named) */
#define PATH_COST_MAP_PTR   FMP_ADDR(0x2b12eu)   /* ...the same pointers, for the image-model code */
#define PATH_FROM_MAP_PTR   FMP_ADDR(0x2b132u)
#define PATH_MAP_3_PTR      FMP_ADDR(0x2b136u)
#define PATH_MAP_4_PTR      FMP_ADDR(0x2b13au)
#define PATH_MAP_BYTES      (BOARD_HEXES * 2)    /* a word per hex */
#define LIST_END_MAP_BYTES  (BOARD_HEXES * 2 + 2)
extern int16_t *ai_graph_list_ends[AI_MOVE_CLASSES];         /* $2B13E: each move class's list ends (AI_GRAPH_LIST_ENDS) */
extern int16_t *ai_graph_list_ends_2[AI_MOVE_CLASSES];         /* $2B14A: a second set (AI_GRAPH_LIST_ENDS_2, read at $21810) */
void alloc_path_maps(void);                                                            /* $163BC */

void path_search(int16_t *cost_map, int16_t *from_map, int16_t start, int16_t *list_end, int16_t *neighbours);  /* $16474 */
int16_t build_move_graph(int16_t block_mask, int16_t *list_end, int16_t *neighbours);  /* $165A4 */
void update_move_graph_around(int16_t col, int16_t row, int16_t block_mask, int16_t *list_end,
                              int16_t *neighbours);                                    /* $16634 */
int16_t min_cost_hex(const int16_t *cost_map, const int16_t *hexes, int16_t *best_out);   /* $1655A */

#endif
