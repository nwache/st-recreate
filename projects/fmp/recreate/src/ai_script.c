/* The computer player's command lists, unit lists and path tracing, verified against the original by
 * test/test_catalog.py (gen_ai_script.py). Word arithmetic stays 16-bit where the original's does (the list sizes, the
 * step counter), so a wrap lands where the original's would. */
#include "machine.h"
#include "ai_script.h"
#include "crt0.h"
#include "hex.h"
#include "pathfind.h"
#include "players.h"
#include "frame.h"
#include "panels.h"
#include "cargo.h"
#include "misc.h"
#include "sound.h"
#include "scores.h"

/* An opcode's entry size: a signed word, indexed with the opcode sign-extended (the original's ext.l). */
static int16_t opcode_size(const uint8_t *image, int16_t opcode)
{
    return (int16_t)be16(image + (AI_COMMAND_SIZES + (uint32_t)(int32_t)opcode * 2u));
}

/* The size of the entry at `entry` (its opcode byte is zero-extended). */
static int16_t command_size(const uint8_t *image, uint32_t entry)
{
    return opcode_size(image, image[entry]);
}

/* The list's end (its terminator) and the bytes of entries before it, summed in a 16-bit word. */
static uint32_t command_list_end(const uint8_t *image, uint32_t list, int16_t *used)
{
    *used = 0;
    while (image[list] != AI_COMMAND_END) {
        int16_t size = command_size(image, list);
        *used = (int16_t)(*used + size);
        list += (uint32_t)(int32_t)size;
    }
    return list;
}

/* $1FE60 */
uint32_t find_ai_command(const uint8_t *image, uint32_t list, uint16_t opcode)
{
    for (; image[list] != AI_COMMAND_END; list += (uint32_t)(int32_t)command_size(image, list))
        if (image[list] == opcode)
            return list;
    return 0;
}

/* $1FE9E */
uint32_t append_ai_command(uint8_t *image, uint32_t list, uint16_t opcode, const uint16_t *operands)
{
    int16_t used;
    uint32_t entry = command_list_end(image, list, &used);
    int16_t operand_count = (int16_t)(opcode_size(image, (int16_t)opcode) - 1);
    if ((int16_t)(used + operand_count) > AI_COMMAND_ROOM)
        return 0;
    uint32_t at = entry;
    image[at++] = (uint8_t)opcode;
    for (int16_t i = 0; operand_count != 0; operand_count--, i++)
        image[at++] = (uint8_t)operands[i];
    image[at] = AI_COMMAND_END;
    return entry;
}

/* $1FF1E: memmove(first + size, first, used - size + 1) with the library's zero-extended word count. */
void drop_first_ai_command(uint8_t *image, uint32_t list)
{
    if (image[list] == AI_COMMAND_END)
        return;
    int16_t used;
    command_list_end(image, list, &used);
    int16_t size = command_size(image, list);
    crt_memmove(image, list + (uint32_t)(int32_t)size, list, (uint16_t)(used - size + 1));
}

/* $1F670. An empty slot (0) reads unit 0's record like any other entry; a match there returns 0. */
int16_t first_unit_of_type_in_list(const uint8_t *image, int16_t type, uint32_t list)
{
    uint32_t unit_table = be32(image + UNIT_TABLE_PTR);
    for (int16_t slot = 0; slot < UNIT_LIST_LEN; slot++) {
        uint16_t unit_no = image[list + (uint32_t)slot];
        if (image[unit_table + ((uint32_t)unit_no << UNIT_RECORD_SHIFT) + UNIT_TYPE] == (uint16_t)type)
            return (int16_t)unit_no;
    }
    return 0;
}

/* $1F6B8 */
void remove_from_unit_list(uint8_t *image, uint16_t unit_no, uint32_t list)
{
    for (int16_t slot = 0; slot < UNIT_LIST_LEN; slot++)
        if (image[list + (uint32_t)slot] == unit_no)
            image[list + (uint32_t)slot] = 0;
}

/* The map word for a hex; the index is sign-extended, like the original's ext.l. */
static int16_t map_word(const uint8_t *image, uint32_t map, int16_t hex)
{
    return (int16_t)be16(image + (map + (uint32_t)(int32_t)hex * 2u));
}

/* $20408. Columns and rows are hex / 24 and hex % 24 as divs.w gives them (truncated). */
void trace_path(uint8_t *image, uint32_t cost_map, uint32_t from_map, int16_t hex, uint32_t cols, uint32_t rows,
                int16_t max_steps)
{
    int16_t steps = map_word(image, cost_map, hex);
    for (; steps > max_steps; steps--)
        hex = map_word(image, from_map, hex);
    wr16(image + PATH_STEPS, (uint16_t)steps);
    cols += (uint32_t)(int32_t)steps;
    rows += (uint32_t)(int32_t)steps;
    for (int16_t left = (int16_t)(steps + 1); left != 0; left--) {
        image[cols--] = (uint8_t)(hex / BOARD_ROWS);
        image[rows--] = (uint8_t)(hex % BOARD_ROWS);
        hex = map_word(image, from_map, hex);
    }
}

/* $1FF82. The walk is the original's: an even column is read for rows 0..22 and the step into each odd
 * column skips one byte, so row 23 of an even column is never looked at. */
int16_t list_ore_hexes(uint8_t *image, uint32_t out)
{
    uint32_t cell = be32(image + UNIT_MAP_PTR), flags = be32(image + HEX_FLAGS_PTR);
    int16_t count = 0;
    for (int16_t col = 0; col < BOARD_COLS; col++) {
        int16_t rows = BOARD_ROWS - 1;
        if (col & 1) {
            cell++;
            rows = BOARD_ROWS;
        }
        for (int16_t row = 0; row < rows; row++) {
            if (image[cell++] < ORE_FIRST)
                continue;
            int16_t player = (int16_t)be16(image + CURRENT_PLAYER);
            uint16_t blocking = (uint16_t)(be16(image + (OTHER_PLAYERS_BITS_LIST + (uint32_t)((int32_t)player * 2)))
                                           | be16(image + ORE_BLOCKING_FLAGS));
            if (be16(image + (flags + (uint32_t)(col * BOARD_ROWS + row) * HEX_FLAG_BYTES)) & blocking)
                continue;
            wr16(image + out, (uint16_t)col);
            wr16(image + out + 2, (uint16_t)row);
            out += 4;
            count++;
        }
    }
    return count;
}

/* $20AB4 */
void ai_command_done(uint8_t *image, uint32_t list)
{
    drop_first_ai_command(image, list);
    wr16(image + AI_LIST_CHANGED, 1);
}

/* $204B0 */
uint32_t find_own_turret_hex(uint8_t *image, int16_t player, uint32_t hexes, uint32_t out)
{
    uint32_t units = be32(image + UNIT_MAP_PTR), table = be32(image + UNIT_TABLE_PTR);
    for (; (int16_t)be16(image + hexes) >= 0; hexes += 4) {
        int32_t hex = (int32_t)(int16_t)be16(image + hexes) * BOARD_ROWS + (int16_t)be16(image + hexes + 2);
        int16_t occupant = image[units + (uint32_t)hex];
        if (occupant == 0 || occupant >= ORE_FIRST)
            continue;
        uint32_t unit = table + ((uint32_t)occupant << UNIT_RECORD_SHIFT);
        if (image[unit + UNIT_TYPE] == TURRET && image[unit + UNIT_OWNER] == (uint16_t)player
            && !(image[unit + UNIT_FLAGS] & FLAG_DESTROYED)) {
            wr32(image + out, be32(image + hexes));
            return 1;
        }
    }
    return 0;
}

/* $2052E */
int16_t ai_best_target(uint8_t *image, uint32_t cost_map, uint32_t hexes, uint32_t from_out, uint32_t target_out)
{
    /* When no hex beats COST_UNREACHED the original leaves best_cell (-4(a5)) and its d7 result
     * uninitialised -- stack garbage and the caller's d7; 0 here. The cases keep away from it. */
    int16_t best = COST_UNREACHED, best_cell = 0, last = 0;
    for (; (int16_t)be16(image + hexes) >= 0; hexes += 4) {
        int16_t cell = 0;
        for (int16_t col = 0; col < BOARD_COLS; col++)
            for (int16_t row = 0; row < BOARD_ROWS; row++, cell++) {
                int16_t cost = (int16_t)be16(image + cost_map + 2u * (uint32_t)cell);
                if (cost == COST_UNREACHED)
                    continue;
                last = (int16_t)(cost + hex_distance(image, col, row, (int16_t)be16(image + hexes),
                                                    (int16_t)be16(image + hexes + 2)));
                if (last < best) {
                    best = last;
                    best_cell = cell;
                    wr32(image + target_out, be32(image + hexes));
                }
            }
    }
    wr16(image + from_out, (uint16_t)(best_cell / BOARD_ROWS));
    wr16(image + from_out + 2, (uint16_t)(best_cell % BOARD_ROWS));
    return last;
}

/* $203D6: the hex's on-board neighbours, HEX_LIST_END-terminated; returns the terminator's address */
uint32_t neighbour_list(uint8_t *image, int16_t col, int16_t row, uint32_t out)
{
    out = collect_neighbour_hexes(image, col, row, NO_HEX, NO_HEX, out);
    wr16(image + out, HEX_LIST_END);
    return out;
}

/* $205E0: the current player's weather layers that are neither stuck nor destroyed, each through
 * build_move_graph (its type's barred flags, the other players' bits, HEX_OCCUPIED, and HEX_OFF_BOARD -- the
 * original's `bset #6` on the mask word in memory, a byte operation on its high byte) and
 * path_search from its hex; the cheapest of the layers' paths to a neighbour of each reachable ore hex wins
 * (below COST_UNREACHED, the first of equals kept). The original also reads its astronef's hex, unused. */
uint32_t ai_plan_ore_run(uint8_t *image, uint32_t list)
{
    FRAME_ARRAY(ore_hexes, ORE_HEXES_MAX * HEX_PAIR_BYTES);
    FRAME_ARRAY(neighbours, NEIGHBOUR_LIST_BYTES);
    FRAME_ARRAY(best_neighbour, HEX_PAIR_BYTES);
    int16_t ore_count = list_ore_hexes(image, ore_hexes), player = (int16_t)be16(image + CURRENT_PLAYER);
    int16_t layers[UNIT_COUNT], kept = 0;     /* the original has room for 16 (one layer a player, in play) */
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += 1u << UNIT_RECORD_SHIFT)
        if (image[unit + UNIT_OWNER] == player && image[unit + UNIT_TYPE] == LAYER
            && !(image[unit + UNIT_FLAGS] & (FLAG_STUCK | FLAG_DESTROYED)))
            layers[kept++] = unit_no;
    if (!kept)
        return 0;
    int16_t best_cost = ORE_RUN_NO_COST, best = 0;
    uint16_t operands[] = {0, 0, 0, 0};       /* layer, ore col, ore row, and the original's trailing 0 word */
    uint32_t cost_map = be32(image + PATH_COST_MAP_PTR);
    for (int16_t i = 0; i < kept; i++) {
        uint32_t layer = unit_record(image, layers[i]);
        uint16_t others = be16(image + (OTHER_PLAYERS_BITS + (uint32_t)((int32_t)player * 2)));
        int16_t mask = (int16_t)(be16(image + TYPE_BARRED_HEX_FLAGS + 2u * image[layer + UNIT_TYPE]) | others | HEX_OCCUPIED
                                 | HEX_OFF_BOARD);
        build_move_graph(image, mask, be32(image + AI_GRAPH_LIST_ENDS), be32(image + AI_GRAPH_NEIGHBOURS));
        int16_t start = (int16_t)((int8_t)image[layer + UNIT_COL] * BOARD_ROWS + (int8_t)image[layer + UNIT_ROW]);
        path_search(image, cost_map, be32(image + PATH_FROM_MAP_PTR), start, be32(image + AI_GRAPH_LIST_ENDS),
                    be32(image + AI_GRAPH_NEIGHBOURS));
        uint32_t ore = ore_hexes;
        for (int16_t n = 0; n < ore_count; n++, ore += HEX_PAIR_BYTES) {
            neighbour_list(image, (int16_t)be16(image + ore), (int16_t)be16(image + ore + 2), neighbours);
            int16_t cost = min_cost_hex(image, cost_map, neighbours, best_neighbour);
            if (cost < COST_UNREACHED && cost < best_cost) {
                best_cost = cost;
                operands[1] = be16(image + ore);
                operands[2] = be16(image + ore + 2);
                best = layers[i];
            }
        }
    }
    if (!best)
        return 0;
    operands[0] = (uint16_t)best;
    return append_ai_command(image, list, AI_ORE_RUN, operands);
}

/* the unit map's cell for (col, row) */
static uint32_t unit_map_cell(const uint8_t *image, int16_t col, int16_t row)
{
    return be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row);
}

/* $2030E: `unit` (record of `unit_no`) moved from the path's first hex to hex `steps` (animate_unit_move first when
 * `animate`): off the unit map there, on it here; facing the last step's direction when that is a neighbour */
void ai_move_unit_along(uint8_t *image, uint32_t unit, int16_t unit_no, int16_t steps, int16_t animate, uint32_t cols,
                        uint32_t rows)
{
    image[unit_map_cell(image, image[cols], image[rows])] = 0;
    if (animate)
        animate_unit_move(image, unit_no, steps, cols, rows);
    uint32_t last = (uint32_t)(int32_t)steps, before = (uint32_t)(int32_t)(int16_t)(steps - 1);
    uint8_t col = image[cols + last], row = image[rows + last];
    image[unit_map_cell(image, col, row)] = (uint8_t)unit_no;
    image[unit + UNIT_COL] = col;
    image[unit + UNIT_ROW] = row;
    if (steps > 0) {
        int16_t facing = hex_direction_to(image, image[cols + before], image[rows + before], col, row);
        if (facing >= 0)
            image[unit + UNIT_FACING] = (uint8_t)facing;
    }
}

/* $200D2: a barge (`unit`, record of `unit_no`; two hexes) moved along a path from one of its hexes. One step to a
 * hex next to its rear pivots it: the end on the path's first hex (its front) moves to the path's second, the rear
 * stays. Otherwise (steps > 0) both hexes leave the unit map and end on the path's last two (animate_unit_move first
 * when `animate`). Its facing is the direction from its first hex to its second. */
void ai_move_barge(uint8_t *image, uint32_t unit, int16_t unit_no, int16_t steps, int16_t animate, uint32_t cols, uint32_t rows)
{
    int front_first = image[cols] == (int8_t)image[unit + UNIT_COL] && image[rows] == (int8_t)image[unit + UNIT_ROW];
    uint32_t front = front_first ? UNIT_COL : UNIT_COL2;
    uint32_t rear = front_first ? UNIT_COL2 : UNIT_COL;
    int16_t rear_col = (int8_t)image[unit + rear], rear_row = (int8_t)image[unit + rear + 1];
    if (steps == 1 && (uint16_t)hexes_adjacent(image, image[cols + 1], image[rows + 1], rear_col, rear_row)) {
        image[unit_map_cell(image, image[cols], image[rows])] = 0;
        uint8_t col = image[cols + 1], row = image[rows + 1];
        image[unit_map_cell(image, col, row)] = (uint8_t)unit_no;
        image[unit + front] = col;
        image[unit + front + 1] = row;
        image[unit + UNIT_FACING] = (uint8_t)hex_direction_to(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW],
                                                              (int8_t)image[unit + UNIT_COL2], (int8_t)image[unit + UNIT_ROW2]);
    } else if (steps > 0) {
        image[unit_map_cell(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW])] = 0;
        image[unit_map_cell(image, (int8_t)image[unit + UNIT_COL2], (int8_t)image[unit + UNIT_ROW2])] = 0;
        if (animate)
            animate_unit_move(image, unit_no, steps, cols, rows);
        uint32_t last = (uint32_t)(int32_t)steps, before = (uint32_t)(int32_t)(int16_t)(steps - 1);
        uint8_t col = image[cols + before], row = image[rows + before];
        image[unit_map_cell(image, col, row)] = (uint8_t)unit_no;
        image[unit + UNIT_COL] = col;
        image[unit + UNIT_ROW] = row;
        col = image[cols + last], row = image[rows + last];
        image[unit_map_cell(image, col, row)] = (uint8_t)unit_no;
        image[unit + UNIT_COL2] = col;
        image[unit + UNIT_ROW2] = row;
        image[unit + UNIT_FACING] = (uint8_t)hex_direction_to(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW], col, row);
    }
}

/* ---- run_ai_command $1F6E8 and ai_run_action $2000C: the computer's moves carried out ---- */

/* run_ai_command's busy-waits on SAMPLE_PLAYING around the capture sound: the original's re-reads of it */
#define CAPTURE_SOUND_WAIT_PC   0x1fbb8u
#define CAPTURE_DONE_WAIT_PC    0x1fc04u

/* a command's next operand byte, zero-extended (the original's `move.b (a2)+`) */
static int16_t next_operand(const uint8_t *image, uint32_t *cursor)
{
    return image[(*cursor)++];
}

/* the long in the four bytes at `at`, read byte by byte as the original copies them: AI_ACT_MOVE's pointers sit at
 * odd offsets, where a 68000 long read (be32 on target) is an address error */
static uint32_t bytes_to_long(const uint8_t *image, uint32_t at)
{
    return (uint32_t)image[at] << 24 | (uint32_t)image[at + 1] << 16 | (uint32_t)image[at + 2] << 8 | image[at + 3];
}

/* the player's hold list loses `unit_no` when `carrier` is an astronef (a unit unloaded from its hold) */
static void leave_astronef_hold(uint8_t *image, int16_t carrier, uint32_t carrier_record, int16_t unit_no)
{
    if (carrier < ASTRONEF_FIRST || carrier >= ASTRONEF_END)
        return;
    uint32_t slot = image[carrier_record + UNIT_SLOT];
    remove_from_unit_list(image, (uint16_t)unit_no, be32(image + (PLAYER_UNIT_LISTS + 4u * slot)));
    uint32_t count = PLAYER_HOLD_COUNTS + 2u * slot;
    wr16(image + count, (uint16_t)(be16(image + count) - 1));
}

/* the action points spent, then the tide redrawn over the board */
static void spend_and_retide(uint8_t *image, int16_t cost)
{
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - cost));
    apply_tide_to_board(image);
}

static int action_points_cover(const uint8_t *image, int16_t cost)
{
    return (int16_t)be16(image + ACTION_POINTS) >= cost;
}

/* AI_ACT_MOVE {unit, steps, cols pointer, rows pointer}: the path's bytes (trace_path's) followed with animation, the
 * view centred on the unit before and after; a step costs a point */
static uint32_t command_move(uint8_t *image, uint32_t cursor)
{
    int16_t unit_no = next_operand(image, &cursor), steps = next_operand(image, &cursor);
    if (!action_points_cover(image, steps))
        return 0;
    uint32_t cols = bytes_to_long(image, cursor), rows = bytes_to_long(image, cursor + 4);
    uint32_t unit = unit_record(image, unit_no);
    center_view_on(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW]);
    if (steps) {
        wr16(image + SHOT_ANIMATING, 1);
        if (image[unit + UNIT_TYPE] == BARGE)
            ai_move_barge(image, unit, unit_no, steps, 1, cols, rows);
        else
            ai_move_unit_along(image, unit, unit_no, steps, 1, cols, rows);
        wr16(image + SHOT_ANIMATING, 0);
    }
    center_view_on(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW]);
    apply_tide_to_board(image);                /* the tide first, then the points: this opcode's own order */
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - steps));
    return 1;
}

/* AI_ACT_UNLOAD {carrier, item, col, row}: the item (a unit or ore) put down from the carrier (place_item_at, with the
 * carrier's rings computed first); a unit set free; it leaves an astronef's hold list, or any other carrier's cargo
 * -- ore as the first slot holding ore of that number or above, a unit as every slot holding it */
static uint32_t command_unload(uint8_t *image, uint32_t cursor)
{
    if (!action_points_cover(image, 1))
        return 0;
    int16_t carrier = next_operand(image, &cursor), item = next_operand(image, &cursor);
    int16_t col = next_operand(image, &cursor), row = next_operand(image, &cursor);
    uint32_t carrier_record = unit_record(image, carrier);
    unit_neighbour_hexes(image, carrier_record, NEAR_RING_HEXES, 1);
    unit_neighbour_hexes(image, carrier_record, TURRET_RING_HEXES, 0);
    if (place_item_at(image, col, row, item, carrier, (int16_t)be16(image + CURRENT_PLAYER)))
        return 0;
    if (item < ORE_FIRST) {
        uint32_t unit = unit_record(image, item);
        image[unit + UNIT_FLAGS] = FLAG_FREE;
        wr16(image + unit + UNIT_TRANSPORTER, 0);
    }
    if (carrier >= ASTRONEF_FIRST && carrier < ASTRONEF_END) {
        leave_astronef_hold(image, carrier, carrier_record, item);
    } else {
        for (uint32_t slot = 0; slot < CARGO_SLOTS; slot++) {
            uint8_t *held = image + carrier_record + UNIT_CARGO + slot;
            if (item >= ORE_FIRST ? *held >= item : *held == item) {
                *held = 0;
                if (item >= ORE_FIRST)
                    break;
            }
        }
    }
    spend_and_retide(image, 1);
    return 1;
}

/* AI_ACT_LOAD {transporter, col, row}: what stands on the hex (the unit map, else the pontoon map) loaded aboard; its
 * cell emptied, and a barge's two hexes on the unit map too */
static uint32_t command_load(uint8_t *image, uint32_t cursor)
{
    if (!action_points_cover(image, 1))
        return 0;
    int16_t transporter_no = next_operand(image, &cursor);
    int16_t col = next_operand(image, &cursor), row = next_operand(image, &cursor);
    uint32_t transporter = unit_record(image, transporter_no);
    uint32_t hex = (uint32_t)((int32_t)col * BOARD_ROWS + row);
    uint32_t cell = be32(image + UNIT_MAP_PTR) + hex;
    int16_t item = image[cell];
    if (!item) {
        cell = be32(image + PONTOON_MAP_PTR) + hex;
        item = image[cell];
    }
    int16_t refused = item >= ORE_FIRST ? load_ore_into(image, item, transporter) : load_unit_into(image, item, transporter);
    if (refused)
        return 0;
    image[cell] = 0;
    if (item >= BARGE_FIRST && item < BARGE_END) {
        uint32_t barge = unit_record(image, item), map = be32(image + UNIT_MAP_PTR);
        image[map + (uint32_t)((int32_t)(int8_t)image[barge + UNIT_COL] * BOARD_ROWS + (int8_t)image[barge + UNIT_ROW])] = 0;
        image[map + (uint32_t)((int32_t)(int8_t)image[barge + UNIT_COL2] * BOARD_ROWS + (int8_t)image[barge + UNIT_ROW2])] = 0;
    }
    spend_and_retide(image, 1);
    return 1;
}

/* AI_ACT_FIRE {col, row, shooter, shooter}: both shooters turned to the target and a shot spent; what stands there (the
 * pontoon map first) copied to record 0, destroyed and the shot animated. Two points; returns 0 even when done */
static uint32_t command_fire(uint8_t *image, uint32_t cursor)
{
    if (!action_points_cover(image, AI_FIRE_COST))
        return 0;
    int16_t col = next_operand(image, &cursor), row = next_operand(image, &cursor);
    center_view_on(image, col, row);
    for (int shooter = 0; shooter < AI_FIRE_SHOOTERS; shooter++) {
        uint32_t unit = unit_record(image, next_operand(image, &cursor));
        image[unit + UNIT_FACING] = (uint8_t)ring_direction(image, (int8_t)image[unit + UNIT_COL], (int8_t)image[unit + UNIT_ROW],
                                                            col, row);
        image[unit + UNIT_SHOTS]--;
    }
    uint32_t hex = (uint32_t)((int32_t)col * BOARD_ROWS + row);
    int16_t target = image[be32(image + PONTOON_MAP_PTR) + hex];
    if (!target)
        target = image[be32(image + UNIT_MAP_PTR) + hex];
    uint32_t record0 = be32(image + UNIT_TABLE_PTR), victim = unit_record(image, target);
    for (uint32_t byte = 0; byte < 1u << UNIT_RECORD_SHIFT; byte++)
        image[record0 + byte] = image[victim + byte];
    destroy_item_at(image, col, row, target);
    int16_t y = hex_screen_y(image, col);
    animate_shot(image, hex_screen_x(image, col, row), y);
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - AI_FIRE_COST));
    count_reserve_units(image);
    apply_tide_to_board(image);
    return 0;
}

/* AI_ACT_TAKE_OVER {unit, player, slot}: the unit changes hands to the capture sound, waited out before and after; one
 * point; returns 0 even when done (and when the kit's wait cap runs out: the case is void then) */
static uint32_t command_take_over(uint8_t *image, uint32_t cursor)
{
    if (!action_points_cover(image, 1))
        return 0;
    if (!sample_waited_out(image, CAPTURE_SOUND_WAIT_PC))
        return 0;
    sfx_02(image);
    int16_t unit_no = next_operand(image, &cursor), player = next_operand(image, &cursor);
    change_unit_owner(image, unit_record(image, unit_no), player, image[cursor]);
    spend_and_retide(image, 1);
    sample_waited_out(image, CAPTURE_DONE_WAIT_PC);
    return 0;
}

/* AI_ACT_REPAIR_TURRET {turret}: the turret set free again and its slot's intact turrets counted up; two points, no
 * tide; returns 0 (ai_run_action cannot issue it: its operand count there is 0, so it becomes AI_ACT_NONE) */
static uint32_t command_repair_turret(uint8_t *image, uint32_t cursor)
{
    if (!action_points_cover(image, AI_REPAIR_COST))
        return 0;
    uint32_t turret = unit_record(image, image[cursor]);
    image[turret + UNIT_FLAGS] = FLAG_FREE;
    uint32_t left = TURRETS_LEFT + 2u * image[turret + UNIT_SLOT];
    wr16(image + left, (uint16_t)(be16(image + left) + 1));
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - AI_REPAIR_COST));
    return 0;
}

/* AI_ACT_BUILD {builder, col, row, type}: the builder's first cargo slot emptied, a unit of the type taken from the
 * reserve (take_unit_from_reserve) and put on the hex */
static uint32_t command_build(uint8_t *image, uint32_t cursor)
{
    if (!action_points_cover(image, 1))
        return 0;
    int16_t builder_no = next_operand(image, &cursor);
    int16_t col = next_operand(image, &cursor), row = next_operand(image, &cursor), type = next_operand(image, &cursor);
    uint32_t builder = unit_record(image, builder_no);
    image[builder + UNIT_CARGO] = 0;
    int16_t built = take_unit_from_reserve(image, type, builder);
    image[be32(image + UNIT_MAP_PTR) + (uint32_t)((int32_t)col * BOARD_ROWS + row)] = (uint8_t)built;
    uint32_t unit = unit_record(image, built);
    image[unit + UNIT_COL] = (uint8_t)col;
    image[unit + UNIT_ROW] = (uint8_t)row;
    spend_and_retide(image, 1);
    return 1;
}

/* AI_ACT_CAPTURE_ASTRONEF {astronef, new owner, loser}: a point spent first, then capture_astronef */
static uint32_t command_capture_astronef(uint8_t *image, uint32_t cursor)
{
    if ((int16_t)be16(image + ACTION_POINTS) <= 0)
        return 0;
    wr16(image + ACTION_POINTS, (uint16_t)(be16(image + ACTION_POINTS) - 1));
    int16_t astronef = next_operand(image, &cursor), new_owner = next_operand(image, &cursor);
    capture_astronef(image, unit_record(image, astronef), new_owner, image[cursor]);
    if (game_halted())                     /* the original hangs in end_of_game (host only) */
        return 1;
    apply_tide_to_board(image);
    return 1;
}

/* AI_ACT_PLACE_BARGE {carrier, barge, col, row, col2, row2}: the barge put down on two hexes, facing from the first to
 * the second, free and carried by none; it leaves an astronef carrier's hold. One point, spent without a check */
static uint32_t command_place_barge(uint8_t *image, uint32_t cursor)
{
    int16_t carrier = next_operand(image, &cursor), barge_no = next_operand(image, &cursor);
    int16_t col = next_operand(image, &cursor), row = next_operand(image, &cursor);
    int16_t col2 = next_operand(image, &cursor), row2 = next_operand(image, &cursor);
    uint32_t barge = unit_record(image, barge_no), map = be32(image + UNIT_MAP_PTR);
    image[barge + UNIT_COL] = (uint8_t)col;
    image[barge + UNIT_ROW] = (uint8_t)row;
    image[barge + UNIT_COL2] = (uint8_t)col2;
    image[barge + UNIT_ROW2] = (uint8_t)row2;
    image[barge + UNIT_FLAGS] = FLAG_FREE;
    wr16(image + barge + UNIT_TRANSPORTER, 0);
    image[map + (uint32_t)((int32_t)col * BOARD_ROWS + row)] = (uint8_t)barge_no;
    image[map + (uint32_t)((int32_t)col2 * BOARD_ROWS + row2)] = (uint8_t)barge_no;
    image[barge + UNIT_FACING] = (uint8_t)hex_direction_to(image, col, row, col2, row2);
    leave_astronef_hold(image, carrier, unit_record(image, carrier), barge_no);
    spend_and_retide(image, 1);
    return 1;
}

/* $1F6E8: carries out one command {opcode, operand bytes} at `command`, COMPUTER_VIEW_SHOWN dropped first. 1 when
 * done; 0 when the points do not cover it, the move is refused, or for the opcodes that report 0 regardless */
uint32_t run_ai_command(uint8_t *image, uint32_t command)
{
    clear_game_halted();
    wr16(image + COMPUTER_VIEW_SHOWN, 0);
    uint32_t operands = command + 1;
    switch (image[command]) {
    case AI_ACT_MOVE:              return command_move(image, operands);
    case AI_ACT_UNLOAD:            return command_unload(image, operands);
    case AI_ACT_LOAD:              return command_load(image, operands);
    case AI_ACT_FIRE:              return command_fire(image, operands);
    case AI_ACT_TAKE_OVER:         return command_take_over(image, operands);
    case AI_ACT_REPAIR_TURRET:     return command_repair_turret(image, operands);
    case AI_ACT_BUILD:             return command_build(image, operands);
    case AI_ACT_CAPTURE_ASTRONEF:  return command_capture_astronef(image, operands);
    case AI_ACT_PLACE_BARGE:       return command_place_barge(image, operands);
    default:                   return 0;
    }
}

/* the operand bytes each action carries, by opcode (ai_run_action's jump table); 0 turns the action into AI_ACT_NONE */
static const uint8_t ACTION_OPERANDS[AI_ACT_NONE] = {
    [AI_ACT_MOVE] = 2, [AI_ACT_UNLOAD] = 4, [AI_ACT_LOAD] = 3, [AI_ACT_FIRE] = 4, [AI_ACT_TAKE_OVER] = 3, [AI_ACT_BUILD] = 4,
    [AI_ACT_CAPTURE_ASTRONEF] = 3, [AI_ACT_PLACE_BARGE] = 6,
};
#define AI_ACTION_BYTES     30           /* ai_run_action's command buffer in its frame */
#define AI_PATH_POINTER_WORDS 4          /* AI_ACT_MOVE's cols and rows pointers (two longs), copied byte for byte after its operands */

/* $2000C: action `opcode` with its operand words (their low bytes; AI_ACT_MOVE's two path pointers follow as longs, i.e.
 * two words each) built into a command and carried out at once, then the board redrawn. An opcode with no operand
 * count, or out of range, becomes AI_ACT_NONE (refused). Returns run_ai_command's verdict. */
int16_t ai_run_action(uint8_t *image, int16_t opcode, const uint16_t *operands)
{
    FRAME_ARRAY(command, AI_ACTION_BYTES);
    uint16_t count = (uint16_t)opcode < AI_ACT_NONE ? ACTION_OPERANDS[opcode] : 0;
    if (!count)
        opcode = AI_ACT_NONE;
    uint32_t at = command;
    image[at++] = (uint8_t)opcode;
    for (uint16_t n = 0; n < count; n++)
        image[at++] = (uint8_t)operands[n];
    if (opcode == AI_ACT_MOVE)
        for (uint16_t word = 0; word < AI_PATH_POINTER_WORDS; word++) {
            image[at++] = (uint8_t)(operands[count + word] >> 8);
            image[at++] = (uint8_t)operands[count + word];
        }
    int16_t verdict = (int16_t)run_ai_command(image, command);
    if (game_halted())
        return verdict;
    redraw_board(image);
    return verdict;
}
