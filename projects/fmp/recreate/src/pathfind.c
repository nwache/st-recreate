/* pathfind module helpers, verified against the original by test/test_catalog.py (gen_players.py). */
#include "machine.h"
#include "pathfind.h"
#include "hex.h"
#include "players.h"
#include "tos.h"

/* a word array's byte offset for a signed word index, sign-extended like the original's `add.w; 0(an,dn.w)` */
static uint32_t word_index(int16_t index)
{
    return (uint32_t)(int32_t)(int16_t)(index * 2);
}

/* $1655A: the cheapest hex of a {col,row} list ended by a negative column; its pair is copied to
 * best_out (only when strictly cheaper than 32000 and than the best so far) */
int16_t min_cost_hex(uint8_t *image, uint32_t cost_map, uint32_t hexes, uint32_t best_out)
{
    int16_t best = COST_UNREACHED;
    for (; (int16_t)be16(image + hexes) >= 0; hexes += 4) {
        int32_t offset = (int32_t)(int16_t)be16(image + hexes) * COST_COLUMN_BYTES + (int32_t)(int16_t)be16(image + hexes + 2) * 2;
        int16_t cost = (int16_t)be16(image + cost_map + (uint32_t)offset);
        if (cost < best) {
            best = cost;
            wr32(image + best_out, be32(image + hexes));
        }
    }
    return best;
}

/* $16474 (asm): breadth-first from `start` over the move graph: every hex's cost (steps from start;
 * COST_UNREACHED if none) and from_map entry (the hex it was reached from; FROM_UNREACHED if none, the start
 * 0). The queue (PATH_QUEUE_PTR) is cleared too; the start itself is never queued, its neighbours go from
 * entry 1. Indices are word offsets (`add.w`), as the original's. */
void path_search(uint8_t *image, uint32_t cost_map, uint32_t from_map, int16_t start, uint32_t list_end,
                 uint32_t neighbours)
{
    wr16(image + PATH_SEARCH_BUSY, 1);
    uint32_t queue = be32(image + PATH_QUEUE_PTR);
    for (uint32_t cell = 0; cell < BOARD_HEXES; cell++) {
        wr16(image + cost_map + 2 * cell, COST_UNREACHED);
        wr16(image + from_map + 2 * cell, FROM_UNREACHED);
        wr16(image + queue + 2 * cell, 0);
    }
    int16_t hex = start, tail = 0, head = 0;
    wr16(image + (cost_map + word_index(hex)), 0);
    wr16(image + (from_map + word_index(hex)), 0);
    for (;;) {
        int16_t end = (int16_t)be16(image + (list_end + word_index(hex)));
        for (int16_t slot = (int16_t)(hex * GRAPH_SLOTS); slot < end; slot++) {
            int16_t next = (int16_t)be16(image + (neighbours + word_index(slot)));
            if ((int16_t)be16(image + (from_map + word_index(next))) >= 0)
                continue;
            wr16(image + (cost_map + word_index(next)), (uint16_t)(be16(image + (cost_map + word_index(hex))) + 1));
            wr16(image + (from_map + word_index(next)), (uint16_t)hex);
            tail++;
            wr16(image + (queue + word_index(tail)), (uint16_t)next);
        }
        head++;
        if (head > tail)
            break;
        hex = (int16_t)be16(image + (queue + word_index(head)));
    }
    wr16(image + PATH_SEARCH_BUSY, 0);
}

/* one hex's list of the move graph: its on-board neighbours whose hex_flags share no bit with block_mask,
 * from slot hex * GRAPH_SLOTS; list_end[hex] = the slot after the last */
static void build_hex_list(uint8_t *image, int16_t col, int16_t row, int16_t hex, int16_t block_mask, uint32_t list_end,
                           uint32_t neighbours)
{
    uint32_t deltas = (col & 1) ? NEIGHBOUR_DELTAS_ODD : NEIGHBOUR_DELTAS_EVEN;
    uint32_t flags = be32(image + HEX_FLAGS_PTR);
    int16_t slot = (int16_t)(hex * GRAPH_SLOTS);
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(image, col, row, dir))
            continue;
        int16_t next = (int16_t)(hex + be16(image + deltas + 2u * (uint32_t)dir));
        if (be16(image + (flags + word_index(next))) & (uint16_t)block_mask)
            continue;
        wr16(image + (neighbours + word_index(slot)), (uint16_t)next);
        slot++;
    }
    wr16(image + (list_end + word_index(hex)), (uint16_t)slot);
}

/* $165A4 (asm): the move graph of the whole board; returns the hex count */
int16_t build_move_graph(uint8_t *image, int16_t block_mask, uint32_t list_end, uint32_t neighbours)
{
    wr16(image + BUILD_GRAPH_BUSY, 1);
    int16_t hex = 0;
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++, hex++)
            build_hex_list(image, col, row, hex, block_mask, list_end, neighbours);
    wr16(image + BUILD_GRAPH_BUSY, 0);
    return hex;
}

/* $16634: the move-graph lists of the on-board hexes around (col, row), after a unit there moved */
void update_move_graph_around(uint8_t *image, int16_t col, int16_t row, int16_t block_mask, uint32_t list_end,
                              uint32_t neighbours)
{
    wr16(image + UPDATE_GRAPH_BUSY, 1);
    for (int16_t dir = 0; dir < HEX_DIRECTIONS; dir++) {
        if (!(uint16_t)hex_step_on_board(image, col, row, dir))
            continue;
        int16_t next_col = col, next_row = row;
        hex_neighbour(image, &next_col, &next_row, dir);
        build_hex_list(image, next_col, next_row, (int16_t)(next_col * BOARD_ROWS + next_row), block_mask, list_end,
                       neighbours);
    }
    wr16(image + UPDATE_GRAPH_BUSY, 0);
}

/* $163BC: Malloc the search maps -- the cost, from and queue maps and two more, a word per hex -- then six
 * list_end maps a word longer */
void alloc_path_maps(uint8_t *image)
{
    const uint32_t maps[] = {PATH_COST_MAP_PTR, PATH_FROM_MAP_PTR, PATH_QUEUE_PTR, PATH_MAP_3_PTR, PATH_MAP_4_PTR};
    for (uint32_t i = 0; i < sizeof maps / sizeof maps[0]; i++)
        wr32(image + maps[i], (uint32_t)gemdos_malloc(image, PATH_MAP_BYTES));
    for (uint32_t i = 0; i < LIST_END_MAPS; i++)
        wr32(image + AI_GRAPH_LIST_ENDS + 4 * i, (uint32_t)gemdos_malloc(image, LIST_END_MAP_BYTES));
}
