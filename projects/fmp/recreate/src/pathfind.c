/* pathfind module: the move graph and the breadth-first search over it, verified against the original on the target
 * (make test; gen_players.py and the AI batches). Native (batch 139): the neighbour deltas, the busy words and the
 * maps' pointers are defined here, pinned (include/fmp_at.h); a map is a word per hex, a list a word per entry. */
#include "machine.h"
#include "fmp_at.h"
#include "pathfind.h"
#include "hex.h"
#include "players.h"
#include "tos.h"

/* the neighbour's hex index less the hex's, by direction, from an odd column and from an even one */
FMP_AT(0x28fa6) const int16_t neighbour_deltas_odd[HEX_DIRECTIONS] = {-24, 1, 24, 23, -1, -25};
FMP_AT(0x28fb2) const int16_t neighbour_deltas_even[HEX_DIRECTIONS] = {-23, 1, 25, 24, -1, -24};
FMP_AT(0x2b12a) int16_t *path_queue;
FMP_AT(0x2b12e) int16_t *path_cost_map;
FMP_AT(0x2b132) int16_t *path_from_map;
FMP_AT(0x2b136) int16_t *path_map_3;
FMP_AT(0x2b13a) int16_t *path_map_4;
FMP_AT(0x2b13e) int16_t *ai_graph_list_ends[AI_MOVE_CLASSES];
FMP_AT(0x2b14a) int16_t *ai_graph_list_ends_2[AI_MOVE_CLASSES];
FMP_AT(0x2b156) int16_t path_search_busy;
FMP_AT(0x2b158) int16_t build_graph_busy;
FMP_AT(0x2b15e) int16_t update_graph_busy;

/* entry `index` of a word array, the index a signed word as the original's `add.w; 0(an,dn.w)` */
static int16_t *word_at(int16_t *array, int16_t index)
{
    return (int16_t *)((uint8_t *)array + (int16_t)(index * 2));
}

/* $1655A: the cheapest hex of a {col,row} list ended by a negative column; its pair is copied to best_out (only when
 * strictly cheaper than 32000 and than the best so far) */
int16_t min_cost_hex(const int16_t *cost_map, const int16_t *hexes, int16_t *best_out)
{
    int16_t best = COST_UNREACHED;
    for (; hexes[0] >= 0; hexes += 2) {
        int32_t offset = (int32_t)hexes[0] * COST_COLUMN_BYTES + (int32_t)hexes[1] * 2;
        int16_t cost = *(const int16_t *)((const uint8_t *)cost_map + offset);
        if (cost < best) {
            best = cost;
            best_out[0] = hexes[0];
            best_out[1] = hexes[1];
        }
    }
    return best;
}

#define FILL_UNROLL         4                    /* fill_map's longs a pass */

/* every word of a word-per-hex map set to `word` */
static void fill_map(int16_t *map, uint16_t word)
{
    uint32_t pair = (uint32_t)word << 16 | word, *cells = (uint32_t *)map;
    _Static_assert(BOARD_HEXES % (2 * FILL_UNROLL) == 0, "fill_map's loop covers the board");
    for (int16_t n = BOARD_HEXES / (2 * FILL_UNROLL); n > 0; n--) {
        *cells++ = pair;
        *cells++ = pair;
        *cells++ = pair;
        *cells++ = pair;
    }
}

/* path_search (below) to at most `most` steps from `start`: a hex farther stays COST_UNREACHED. Pointers for the original's
 * word offsets, and two words cleared at a time: most of the computer's turn is spent here */
void path_search_within(int16_t most, int16_t *cost_map, int16_t *from_map, int16_t start, const int16_t *list_end,
                        const int16_t *neighbours)
{
    path_search_busy = 1;
    fill_map(cost_map, COST_UNREACHED);
    fill_map(from_map, FROM_UNREACHED);
#ifdef FMP_PINNED
    fill_map(path_queue, 0);                     /* the original's: nothing reads an entry it did not write */
#endif
    int16_t *head = path_queue + 1, *tail = head;    /* the start itself is never queued; entry 0 stays unused */
    int16_t hex = start;
    cost_map[hex] = 0;
    from_map[hex] = 0;
    for (;;) {
        int16_t next_cost = (int16_t)(cost_map[hex] + 1);
        if (next_cost > most)                    /* the queue's costs only rise */
            break;
        const int16_t *slot = neighbours + (int16_t)(hex * GRAPH_SLOTS), *end = neighbours + list_end[hex];
        for (; slot < end; slot++) {
            int16_t next = *slot, *from = &from_map[next];
            if (*from >= 0)
                continue;
            *from = hex;
            cost_map[next] = next_cost;
            *tail++ = next;
        }
        if (head == tail)
            break;
        hex = *head++;
    }
    path_search_busy = 0;
}

/* $16474 (asm): breadth-first from `start` over the move graph: every hex's cost (steps from start; COST_UNREACHED if
 * none) and from_map entry (the hex it was reached from; FROM_UNREACHED if none, the start 0), through path_queue */
void path_search(int16_t *cost_map, int16_t *from_map, int16_t start, int16_t *list_end, int16_t *neighbours)
{
    path_search_within(COST_UNREACHED, cost_map, from_map, start, list_end, neighbours);
}

/* one hex's list of the move graph: its on-board neighbours whose hex_flags share no bit with block_mask, from slot
 * hex * GRAPH_SLOTS; list_end[hex] = the slot after the last */
static void build_hex_list(int16_t col, int16_t row, int16_t hex, int16_t block_mask, int16_t *list_end,
                           int16_t *neighbours)
{
    const int16_t *deltas = (col & 1) ? neighbour_deltas_odd : neighbour_deltas_even;
    int16_t slot = (int16_t)(hex * GRAPH_SLOTS);
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(col, row, dir))
            continue;
        int16_t next = (int16_t)(hex + deltas[dir]);
        if (*word_at((int16_t *)hex_flags, next) & (uint16_t)block_mask)
            continue;
        *word_at(neighbours, slot) = next;
        slot++;
    }
    *word_at(list_end, hex) = slot;
}

/* the rows whose six steps all stay on the board, by the original's rule and by the release's (hex_step_on_board: they
 * differ on the outer two rows only), in every column but the first and the last */
#define INNER_ROW_FIRST     2
#define INNER_ROW_LAST      (BOARD_ROWS - 3)

/* build_hex_list for such a hex, `flags` its hex_flags word: no step to check. `d0`..`d5` are its parity's deltas by
 * direction, neighbour_deltas_odd's or _even's as constants. `slot` is left after the list's last */
#define INNER_NEIGHBOUR(delta)  do { if (!(flags[delta] & mask)) *slot++ = (int16_t)(hex + (delta)); } while (0)
#define INNER_HEX_LIST(d0, d1, d2, d3, d4, d5)  do { INNER_NEIGHBOUR(d0); INNER_NEIGHBOUR(d1); INNER_NEIGHBOUR(d2); \
                                                     INNER_NEIGHBOUR(d3); INNER_NEIGHBOUR(d4); INNER_NEIGHBOUR(d5); } while (0)

/* $165A4 (asm): the move graph of the whole board; returns the hex count. The AI builds three at a time, several times
 * a turn: the hexes away from the edges (INNER_ROW_FIRST) skip hex_step_on_board, which took most of the time */
int16_t build_move_graph(int16_t block_mask, int16_t *list_end, int16_t *neighbours)
{
    build_graph_busy = 1;
    const uint16_t *flags = hex_flags;
    uint16_t mask = (uint16_t)block_mask;
    int16_t hex = 0;
    for (int16_t col = 0; col < BOARD_COLS; col++) {
        int inner_col = col > 0 && col < BOARD_COLS - 1;
        for (int16_t row = 0; row < BOARD_ROWS; row++, hex++, flags++) {
            if (!inner_col || row < INNER_ROW_FIRST || row > INNER_ROW_LAST) {
                build_hex_list(col, row, hex, block_mask, list_end, neighbours);
                continue;
            }
            int16_t *list = neighbours + hex * GRAPH_SLOTS, *slot = list;
            if (col & 1)
                INNER_HEX_LIST(-24, 1, 24, 23, -1, -25);
            else
                INNER_HEX_LIST(-23, 1, 25, 24, -1, -24);
            list_end[hex] = (int16_t)(hex * GRAPH_SLOTS + (slot - list));
        }
    }
    build_graph_busy = 0;
    return hex;
}

/* $16634: the move-graph lists of the on-board hexes around (col, row), after a unit there moved */
void update_move_graph_around(int16_t col, int16_t row, int16_t block_mask, int16_t *list_end, int16_t *neighbours)
{
    update_graph_busy = 1;
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(&next_col, &next_row, dir);
        build_hex_list(next_col, next_row, (int16_t)board_index(next_col, next_row), block_mask, list_end, neighbours);
    }
    update_graph_busy = 0;
}

/* a word-per-hex map's Malloc'd block */
static int16_t *malloc_map(uint32_t bytes)
{
    return (int16_t *)(uintptr_t)gemdos_malloc(bytes);
}

/* $163BC: Malloc the search maps -- the cost, from and queue maps and two more, a word per hex -- then the six list_end
 * maps (both sets of three) a word longer */
void alloc_path_maps(void)
{
    path_cost_map = malloc_map(PATH_MAP_BYTES);
    path_from_map = malloc_map(PATH_MAP_BYTES);
    path_queue = malloc_map(PATH_MAP_BYTES);
    path_map_3 = malloc_map(PATH_MAP_BYTES);
    path_map_4 = malloc_map(PATH_MAP_BYTES);
    for (int i = 0; i < AI_MOVE_CLASSES; i++)
        ai_graph_list_ends[i] = malloc_map(LIST_END_MAP_BYTES);
    for (int i = 0; i < AI_MOVE_CLASSES; i++)
        ai_graph_list_ends_2[i] = malloc_map(LIST_END_MAP_BYTES);
}
