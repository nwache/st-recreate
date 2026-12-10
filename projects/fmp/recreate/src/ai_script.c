/* The computer player's command lists, unit lists and path tracing, native (batch 156); verified on target by
 * atari/splice/test_splice.py (gen_ai_script.py, gen_batch12 and the AI batches). Word arithmetic stays 16-bit where
 * the original's does (the list sizes, the step counter), so a wrap lands where the original's would. The actions
 * run_ai_command carries out call the unit rules still on the image model (LEGACY_IMAGE, records by address). */
#include "machine.h"
#include "ai_script.h"
#include "crt0.h"
#include "hex.h"
#include "pathfind.h"
#include "players.h"
#include "panels.h"
#include "cargo.h"
#include "misc.h"
#include "sound.h"
#include "scores.h"
#include "fmp_at.h"

/* per opcode, its entry's size: 1, 8 (an ore haul), 5 (a layer's errand); the 22 words after them up to
 * ai_kind_unit_values, which no code names (opcodes 13, 14 and 17 read 1, 2, 2 there, the rest 0), are kept for an
 * opcode byte read past the three. A byte past the 25 reads the tables beyond, as the original's. */
FMP_AT(0x29e34) const int16_t ai_command_sizes[AI_COMMAND_SIZE_WORDS] = {
    1, 8, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0,
};
FMP_AT(0x2b1c2) int16_t path_steps;

/* the size of the entry at `entry` (its opcode byte zero-extended, the original's ext.l of it) */
static int16_t command_size(const uint8_t *entry)
{
    return ai_command_sizes[*entry];
}

/* the list's end (its terminator) and the bytes of entries before it, summed in a 16-bit word */
static uint8_t *command_list_end(uint8_t *list, int16_t *used)
{
    *used = 0;
    while (*list != AI_COMMAND_END) {
        int16_t size = command_size(list);
        *used = (int16_t)(*used + size);
        list += size;
    }
    return list;
}

/* $1FE60 */
uint8_t *find_ai_command(uint8_t *list, uint16_t opcode)
{
    for (; *list != AI_COMMAND_END; list += command_size(list))
        if (*list == opcode)
            return list;
    return 0;
}

/* $1FE9E */
uint8_t *append_ai_command(uint8_t *list, uint16_t opcode, const uint16_t *operands)
{
    int16_t used;
    uint8_t *entry = command_list_end(list, &used), *at = entry;
    int16_t operand_count = (int16_t)(ai_command_sizes[(int16_t)opcode] - 1);
    if ((int16_t)(used + operand_count) > AI_COMMAND_ROOM)
        return 0;
    *at++ = (uint8_t)opcode;
    for (int16_t i = 0; operand_count != 0; operand_count--, i++)
        *at++ = (uint8_t)operands[i];
    *at = AI_COMMAND_END;
    return entry;
}

/* $1FF1E: memmove(first + size, first, used - size + 1) with the library's zero-extended word count */
void drop_first_ai_command(uint8_t *list)
{
    if (*list == AI_COMMAND_END)
        return;
    int16_t used;
    command_list_end(list, &used);
    int16_t size = command_size(list);
    crt_memmove(list + size, list, (uint16_t)(used - size + 1));
}

/* $1F670. An empty slot (0) reads unit 0's record like any other entry; a match there returns 0. */
int16_t first_unit_of_type_in_list(int16_t type, const uint8_t *list)
{
    for (int16_t slot = 0; slot < UNIT_LIST_LEN; slot++)
        if (unit_record_at(list[slot])[UNIT_TYPE] == (uint16_t)type)
            return list[slot];
    return 0;
}

/* $1F6B8 */
void remove_from_unit_list(uint16_t unit_no, uint8_t *list)
{
    for (int16_t slot = 0; slot < UNIT_LIST_LEN; slot++)
        if (list[slot] == unit_no)
            list[slot] = 0;
}

/* $20408. Columns and rows are hex / 24 and hex % 24 as divs.w gives them (truncated). */
void trace_path(const int16_t *cost_map, const int16_t *from_map, int16_t hex, uint8_t *cols, uint8_t *rows, int16_t max_steps)
{
    int16_t steps = cost_map[hex];
    for (; steps > max_steps; steps--)
        hex = from_map[hex];
    path_steps = steps;
    cols += steps;
    rows += steps;
    for (int16_t left = (int16_t)(steps + 1); left != 0; left--) {
        *cols-- = (uint8_t)(hex / BOARD_ROWS);
        *rows-- = (uint8_t)(hex % BOARD_ROWS);
        hex = from_map[hex];
    }
}

/* $1FF82. The walk is the original's: an even column is read for rows 0..22 and the step into each odd column skips
 * one byte, so row 23 of an even column is never looked at. Ore is out of reach on the other players' zones and on
 * hexes with a tank's barred bits (the original reads unit_terrain_masks[TANK] as its own word, $290F0). */
int16_t list_ore_hexes(int16_t *out)
{
    const uint8_t *cell = unit_map;
    int16_t count = 0;
    for (int16_t col = 0; col < BOARD_COLS; col++) {
        int16_t rows = BOARD_ROWS - 1;
        if (col & 1) {
            cell++;
            rows = BOARD_ROWS;
        }
        for (int16_t row = 0; row < rows; row++) {
            if (*cell++ < ORE_FIRST)
                continue;
            uint16_t blocking = (uint16_t)(other_players_bits[current_player] | unit_terrain_masks[TANK]);
            if (hex_flags[col * BOARD_ROWS + row] & blocking)
                continue;
            *out++ = col;
            *out++ = row;
            count++;
        }
    }
    return count;
}

/* $20AB4 */
void ai_command_done(uint8_t *list)
{
    drop_first_ai_command(list);
    ai_list_changed = 1;
}

/* $204B0 */
uint32_t find_own_turret_hex(int16_t player, const int16_t *hexes, int16_t *out)
{
    for (; hexes[0] >= 0; hexes += 2) {
        int16_t occupant = unit_map[board_index(hexes[0], hexes[1])];
        if (occupant == 0 || occupant >= ORE_FIRST)
            continue;
        const uint8_t *unit = unit_record_at(occupant);
        if (unit[UNIT_TYPE] == TURRET && unit[UNIT_OWNER] == (uint16_t)player && !(unit[UNIT_FLAGS] & FLAG_DESTROYED)) {
            out[0] = hexes[0];
            out[1] = hexes[1];
            return 1;
        }
    }
    return 0;
}

/* $2052E */
int16_t ai_best_target(const int16_t *cost_map, const int16_t *hexes, int16_t *from_out, int16_t *target_out)
{
    /* When no hex beats COST_UNREACHED the original leaves best_cell (-4(a5)) and its d7 result
     * uninitialised -- stack garbage and the caller's d7; 0 here. The cases keep away from it. */
    int16_t best = COST_UNREACHED, best_cell = 0, last = 0;
    for (; hexes[0] >= 0; hexes += 2) {
        int16_t cell = 0;
        for (int16_t col = 0; col < BOARD_COLS; col++)
            for (int16_t row = 0; row < BOARD_ROWS; row++, cell++) {
                int16_t cost = cost_map[cell];
                if (cost == COST_UNREACHED)
                    continue;
                last = (int16_t)(cost + hex_distance(col, row, hexes[0], hexes[1]));
                if (last < best) {
                    best = last;
                    best_cell = cell;
                    target_out[0] = hexes[0];
                    target_out[1] = hexes[1];
                }
            }
    }
    from_out[0] = (int16_t)(best_cell / BOARD_ROWS);
    from_out[1] = (int16_t)(best_cell % BOARD_ROWS);
    return last;
}

/* $203D6: the hex's on-board neighbours, HEX_LIST_END-terminated; returns the terminator's address */
int16_t *neighbour_list(int16_t col, int16_t row, int16_t *out)
{
    out = collect_neighbour_hexes(col, row, NO_HEX, NO_HEX, out);
    *out = HEX_LIST_END;
    return out;
}

/* $205E0: the current player's weather layers that are neither stuck nor destroyed, each through
 * build_move_graph (its type's barred flags, the other players' bits, HEX_OCCUPIED, and HEX_OFF_BOARD -- the
 * original's `bset #6` on the mask word in memory, a byte operation on its high byte) and
 * path_search from its hex; the cheapest of the layers' paths to a neighbour of each reachable ore hex wins
 * (below COST_UNREACHED, the first of equals kept). The original also reads its astronef's hex, unused. */
uint8_t *ai_plan_ore_run(uint8_t *list)
{
    int16_t ore_hexes[ORE_HEXES_MAX * 2], neighbours[NEIGHBOUR_LIST_BYTES / 2], best_neighbour[2];
    int16_t ore_count = list_ore_hexes(ore_hexes), player = current_player;
    int16_t layers[UNIT_COUNT], kept = 0;     /* the original has room for 16 (one layer a player, in play) */
    const uint8_t *unit = unit_first;
    for (int16_t unit_no = 1; unit_no < UNIT_COUNT; unit_no++, unit += 1u << UNIT_RECORD_SHIFT)
        if (unit[UNIT_OWNER] == player && unit[UNIT_TYPE] == LAYER && !(unit[UNIT_FLAGS] & (FLAG_STUCK | FLAG_DESTROYED)))
            layers[kept++] = unit_no;
    if (!kept)
        return 0;
    int16_t best_cost = ORE_RUN_NO_COST, best = 0;
    uint16_t operands[] = {0, 0, 0, 0};       /* layer, ore col, ore row, and the original's trailing 0 word */
    int16_t *cost_map = path_cost_map, *graph = (int16_t *)ai_graph_neighbours[0];
    for (int16_t i = 0; i < kept; i++) {
        const uint8_t *layer = unit_record_at(layers[i]);
        int16_t mask = (int16_t)(unit_terrain_masks[layer[UNIT_TYPE]] | other_players_bits[player] | HEX_OCCUPIED | HEX_OFF_BOARD);
        build_move_graph(mask, ai_graph_list_ends[0], graph);
        int16_t start = (int16_t)((int8_t)layer[UNIT_COL] * BOARD_ROWS + (int8_t)layer[UNIT_ROW]);
        path_search(cost_map, path_from_map, start, ai_graph_list_ends[0], graph);
        const int16_t *ore = ore_hexes;
        for (int16_t n = 0; n < ore_count; n++, ore += 2) {
            neighbour_list(ore[0], ore[1], neighbours);
            int16_t cost = min_cost_hex(cost_map, neighbours, best_neighbour);
            if (cost < COST_UNREACHED && cost < best_cost) {
                best_cost = cost;
                operands[1] = (uint16_t)ore[0];
                operands[2] = (uint16_t)ore[1];
                best = layers[i];
            }
        }
    }
    if (!best)
        return 0;
    operands[0] = (uint16_t)best;
    return append_ai_command(list, AI_ORE_RUN, operands);
}

/* the unit map's cell for (col, row) */
static uint8_t *unit_cell(int16_t col, int16_t row)
{
    return unit_map + board_index(col, row);
}

/* $2030E: `unit` (record of `unit_no`) moved from the path's first hex to hex `steps` (animate_unit_move first when
 * `animate`): off the unit map there, on it here; facing the last step's direction when that is a neighbour */
void ai_move_unit_along(uint8_t *unit, int16_t unit_no, int16_t steps, int16_t animate, const uint8_t *cols, const uint8_t *rows)
{
    *unit_cell(cols[0], rows[0]) = 0;
    if (animate)
        animate_unit_move(unit_no, steps, cols, rows);
    int16_t before = (int16_t)(steps - 1);
    uint8_t col = cols[steps], row = rows[steps];
    *unit_cell(col, row) = (uint8_t)unit_no;
    unit[UNIT_COL] = col;
    unit[UNIT_ROW] = row;
    if (steps > 0) {
        int16_t facing = hex_direction_to(cols[before], rows[before], col, row);
        if (facing >= 0)
            unit[UNIT_FACING] = (uint8_t)facing;
    }
}

/* the barge's facing: the direction from its first hex to its second */
static void face_second_hex(uint8_t *barge)
{
    barge[UNIT_FACING] = (uint8_t)hex_direction_to((int8_t)barge[UNIT_COL], (int8_t)barge[UNIT_ROW], (int8_t)barge[UNIT_COL2],
                                                   (int8_t)barge[UNIT_ROW2]);
}

/* $200D2: a barge (`unit`, record of `unit_no`; two hexes) moved along a path from one of its hexes. One step to a
 * hex next to its rear pivots it: the end on the path's first hex (its front) moves to the path's second, the rear
 * stays. Otherwise (steps > 0) both hexes leave the unit map and end on the path's last two (animate_unit_move first
 * when `animate`). Its facing is the direction from its first hex to its second. */
void ai_move_barge(uint8_t *unit, int16_t unit_no, int16_t steps, int16_t animate, const uint8_t *cols, const uint8_t *rows)
{
    int front_first = cols[0] == (int8_t)unit[UNIT_COL] && rows[0] == (int8_t)unit[UNIT_ROW];
    int front = front_first ? UNIT_COL : UNIT_COL2, rear = front_first ? UNIT_COL2 : UNIT_COL;
    int16_t rear_col = (int8_t)unit[rear], rear_row = (int8_t)unit[rear + 1];
    if (steps == 1 && (uint16_t)hexes_adjacent(cols[1], rows[1], rear_col, rear_row)) {
        *unit_cell(cols[0], rows[0]) = 0;
        uint8_t col = cols[1], row = rows[1];
        *unit_cell(col, row) = (uint8_t)unit_no;
        unit[front] = col;
        unit[front + 1] = row;
        face_second_hex(unit);
    } else if (steps > 0) {
        *unit_cell((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]) = 0;
        *unit_cell((int8_t)unit[UNIT_COL2], (int8_t)unit[UNIT_ROW2]) = 0;
        if (animate)
            animate_unit_move(unit_no, steps, cols, rows);
        int16_t before = (int16_t)(steps - 1);
        uint8_t col = cols[before], row = rows[before];
        *unit_cell(col, row) = (uint8_t)unit_no;
        unit[UNIT_COL] = col;
        unit[UNIT_ROW] = row;
        col = cols[steps];
        row = rows[steps];
        *unit_cell(col, row) = (uint8_t)unit_no;
        unit[UNIT_COL2] = col;
        unit[UNIT_ROW2] = row;
        unit[UNIT_FACING] = (uint8_t)hex_direction_to((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW], col, row);
    }
}

/* ---- run_ai_command $1F6E8 and ai_run_action $2000C: the computer's moves carried out ---- */

/* run_ai_command's busy-waits on sample_playing around the capture sound: the original's re-reads of it */
#define CAPTURE_SOUND_WAIT_PC   0x1fbb8u
#define CAPTURE_DONE_WAIT_PC    0x1fc04u

/* the long in the four bytes at `at`, read byte by byte as the original copies them: AI_ACT_MOVE's pointers sit at
 * odd offsets, where a 68000 long read is an address error. Volatile, so GCC 16 cannot join the four reads into one
 * long read whatever the flags (splice.py's ALIGNMENT_FLAGS stop it too; the Hatari smoke run, batch 160) */
static const uint8_t *bytes_to_pointer(const uint8_t *at)
{
    const volatile uint8_t *byte = at;
    return (const uint8_t *)(uintptr_t)((uint32_t)byte[0] << 24 | (uint32_t)byte[1] << 16 | (uint32_t)byte[2] << 8
                                        | byte[3]);
}

/* the player's hold list loses `unit_no` when `carrier` is an astronef (a unit unloaded from its hold) */
static void leave_astronef_hold(int16_t carrier, const uint8_t *carrier_record, int16_t unit_no)
{
    if (carrier < ASTRONEF_FIRST || carrier >= ASTRONEF_END)
        return;
    uint8_t slot = carrier_record[UNIT_SLOT];
    remove_from_unit_list((uint16_t)unit_no, player_unit_lists[slot]);
    player_hold_counts[slot] = (int16_t)(player_hold_counts[slot] - 1);
}

/* the action points spent, then the tide redrawn over the board */
static void spend_and_retide(int16_t cost)
{
    action_points = (int16_t)(action_points - cost);
    apply_tide_to_board();
}

/* the unit set free and carried by none (the original's clr.w of its transporter word) */
static void set_free(uint8_t *unit)
{
    unit[UNIT_FLAGS] = FLAG_FREE;
    unit[UNIT_TRANSPORTER] = 0;
    unit[UNIT_TRANSPORTER + 1] = 0;
}

/* AI_ACT_MOVE {unit, steps, cols pointer, rows pointer}: the path's bytes (trace_path's) followed with animation, the
 * view centred on the unit before and after; a step costs a point */
static uint32_t command_move(const uint8_t *operand)
{
    int16_t unit_no = *operand++, steps = *operand++;
    if (action_points < steps)
        return 0;
    const uint8_t *cols = bytes_to_pointer(operand), *rows = bytes_to_pointer(operand + 4);
    uint8_t *unit = unit_record_at(unit_no);
    center_view_on((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]);
    if (steps) {
        shot_animating = 1;
        if (unit[UNIT_TYPE] == BARGE)
            ai_move_barge(unit, unit_no, steps, 1, cols, rows);
        else
            ai_move_unit_along(unit, unit_no, steps, 1, cols, rows);
        shot_animating = 0;
    }
    center_view_on((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW]);
    apply_tide_to_board();                /* the tide first, then the points: this opcode's own order */
    action_points = (int16_t)(action_points - steps);
    return 1;
}

/* AI_ACT_UNLOAD {carrier, item, col, row}: the item (a unit or ore) put down from the carrier (place_item_at, with the
 * carrier's rings computed first); a unit set free; it leaves an astronef's hold list, or any other carrier's cargo
 * -- ore as the first slot holding ore of that number or above, a unit as every slot holding it */
static uint32_t command_unload(const uint8_t *operand)
{
    if (action_points < 1)
        return 0;
    int16_t carrier = *operand++, item = *operand++, col = *operand++, row = *operand++;
    uint8_t *carrier_record = unit_record_at(carrier);
    unit_neighbour_hexes(carrier_record, near_ring_hexes, 1);
    unit_neighbour_hexes(carrier_record, turret_ring_hexes, 0);
    if (place_item_at(col, row, item, carrier, current_player))
        return 0;
    if (item < ORE_FIRST)
        set_free(unit_record_at(item));
    if (carrier >= ASTRONEF_FIRST && carrier < ASTRONEF_END) {
        leave_astronef_hold(carrier, carrier_record, item);
    } else {
        for (int slot = 0; slot < CARGO_SLOTS; slot++) {
            uint8_t *held = carrier_record + UNIT_CARGO + slot;
            if (item >= ORE_FIRST ? *held >= item : *held == item) {
                *held = 0;
                if (item >= ORE_FIRST)
                    break;
            }
        }
    }
    spend_and_retide(1);
    return 1;
}

/* AI_ACT_LOAD {transporter, col, row}: what stands on the hex (the unit map, else the pontoon map) loaded aboard; its
 * cell emptied, and a barge's two hexes on the unit map too */
static uint32_t command_load(const uint8_t *operand)
{
    if (action_points < 1)
        return 0;
    int16_t transporter_no = *operand++, col = *operand++, row = *operand++;
    uint8_t *transporter = unit_record_at(transporter_no);
    int32_t hex = board_index(col, row);
    uint8_t *cell = unit_map + hex;
    int16_t item = *cell;
    if (!item) {
        cell = pontoon_map + hex;
        item = *cell;
    }
    int16_t refused = item >= ORE_FIRST ? load_ore_into(item, transporter) : load_unit_into(item, transporter);
    if (refused)
        return 0;
    *cell = 0;
    if (item >= BARGE_FIRST && item < BARGE_END) {
        const uint8_t *barge = unit_record_at(item);
        *unit_cell((int8_t)barge[UNIT_COL], (int8_t)barge[UNIT_ROW]) = 0;
        *unit_cell((int8_t)barge[UNIT_COL2], (int8_t)barge[UNIT_ROW2]) = 0;
    }
    spend_and_retide(1);
    return 1;
}

/* AI_ACT_FIRE {col, row, shooter, shooter}: both shooters turned to the target and a shot spent; what stands there (the
 * pontoon map first) copied to record 0, destroyed and the shot animated. Two points; returns 0 even when done */
static uint32_t command_fire(const uint8_t *operand)
{
    if (action_points < AI_FIRE_COST)
        return 0;
    int16_t col = *operand++, row = *operand++;
    center_view_on(col, row);
    for (int shooter = 0; shooter < AI_FIRE_SHOOTERS; shooter++) {
        uint8_t *unit = unit_record_at(*operand++);
        unit[UNIT_FACING] = (uint8_t)ring_direction((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW], col, row);
        unit[UNIT_SHOTS]--;
    }
    int32_t hex = board_index(col, row);
    int16_t target = pontoon_map[hex];
    if (!target)
        target = unit_map[hex];
    const uint8_t *victim = unit_record_at(target);
    for (int byte = 0; byte < 1 << UNIT_RECORD_SHIFT; byte++)
        unit_table[byte] = victim[byte];
    destroy_item_at(col, row, target);
    int16_t y = hex_screen_y(col);
    animate_shot(hex_screen_x(col, row), y);
    action_points = (int16_t)(action_points - AI_FIRE_COST);
    count_reserve_units();
    apply_tide_to_board();
    return 0;
}

/* AI_ACT_TAKE_OVER {unit, player, slot}: the unit changes hands to the capture sound, waited out before and after; one
 * point; returns 0 even when done (and when the kit's wait cap runs out: the case is void then) */
static uint32_t command_take_over(const uint8_t *operand)
{
    if (action_points < 1)
        return 0;
    if (!sample_waited_out(CAPTURE_SOUND_WAIT_PC))
        return 0;
    sfx_02();
    int16_t unit_no = *operand++, player = *operand++;
    change_unit_owner(unit_record_at(unit_no), player, *operand);
    spend_and_retide(1);
    sample_waited_out(CAPTURE_DONE_WAIT_PC);
    return 0;
}

/* AI_ACT_REPAIR_TURRET {turret}: the turret set free again and its slot's intact turrets counted up; two points, no
 * tide; returns 0 (ai_run_action cannot issue it: its operand count there is 0, so it becomes AI_ACT_NONE) */
static uint32_t command_repair_turret(const uint8_t *operand)
{
    if (action_points < AI_REPAIR_COST)
        return 0;
    uint8_t *turret = unit_record_at(*operand);
    turret[UNIT_FLAGS] = FLAG_FREE;
    turrets_left[turret[UNIT_SLOT]] = (int16_t)(turrets_left[turret[UNIT_SLOT]] + 1);
    action_points = (int16_t)(action_points - AI_REPAIR_COST);
    return 0;
}

/* AI_ACT_BUILD {builder, col, row, type}: the builder's first cargo slot emptied, a unit of the type taken from the
 * reserve (take_unit_from_reserve) and put on the hex */
static uint32_t command_build(const uint8_t *operand)
{
    if (action_points < 1)
        return 0;
    int16_t builder_no = *operand++, col = *operand++, row = *operand++, type = *operand++;
    uint8_t *builder = unit_record_at(builder_no);
    builder[UNIT_CARGO] = 0;
    int16_t built = take_unit_from_reserve(type, builder);
    *unit_cell(col, row) = (uint8_t)built;
    uint8_t *unit = unit_record_at(built);
    unit[UNIT_COL] = (uint8_t)col;
    unit[UNIT_ROW] = (uint8_t)row;
    spend_and_retide(1);
    return 1;
}

/* AI_ACT_CAPTURE_ASTRONEF {astronef, new owner, loser}: a point spent first, then capture_astronef */
static uint32_t command_capture_astronef(const uint8_t *operand)
{
    if (action_points <= 0)
        return 0;
    action_points = (int16_t)(action_points - 1);
    int16_t astronef = *operand++, new_owner = *operand++;
    capture_astronef(unit_record_at(astronef), new_owner, *operand);
    if (game_halted())                     /* the original hangs in end_of_game (host only) */
        return 1;
    apply_tide_to_board();
    return 1;
}

/* AI_ACT_PLACE_BARGE {carrier, barge, col, row, col2, row2}: the barge put down on two hexes, facing from the first to
 * the second, free and carried by none; it leaves an astronef carrier's hold. One point, spent without a check */
static uint32_t command_place_barge(const volatile uint8_t *operand)
{
    /* volatile: GCC 16 can read the four hex bytes, at an odd offset, as one long (an address error on a 68000) */
    int16_t carrier = *operand++, barge_no = *operand++, col = *operand++, row = *operand++;
    int16_t col2 = *operand++, row2 = *operand++;
    uint8_t *barge = unit_record_at(barge_no);
    barge[UNIT_COL] = (uint8_t)col;
    barge[UNIT_ROW] = (uint8_t)row;
    barge[UNIT_COL2] = (uint8_t)col2;
    barge[UNIT_ROW2] = (uint8_t)row2;
    set_free(barge);
    *unit_cell(col, row) = (uint8_t)barge_no;
    *unit_cell(col2, row2) = (uint8_t)barge_no;
    barge[UNIT_FACING] = (uint8_t)hex_direction_to(col, row, col2, row2);
    leave_astronef_hold(carrier, unit_record_at(carrier), barge_no);
    spend_and_retide(1);
    return 1;
}

/* $1F6E8: carries out one command {opcode, operand bytes} at `command`, computer_view_shown dropped first. 1 when
 * done; 0 when the points do not cover it, the move is refused, or for the opcodes that report 0 regardless */
uint32_t run_ai_command(const uint8_t *command)
{
    clear_game_halted();
    computer_view_shown = 0;
    const uint8_t *operands = command + 1;
    switch (*command) {
    case AI_ACT_MOVE:              return command_move(operands);
    case AI_ACT_UNLOAD:            return command_unload(operands);
    case AI_ACT_LOAD:              return command_load(operands);
    case AI_ACT_FIRE:              return command_fire(operands);
    case AI_ACT_TAKE_OVER:         return command_take_over(operands);
    case AI_ACT_REPAIR_TURRET:     return command_repair_turret(operands);
    case AI_ACT_BUILD:             return command_build(operands);
    case AI_ACT_CAPTURE_ASTRONEF:  return command_capture_astronef(operands);
    case AI_ACT_PLACE_BARGE:       return command_place_barge(operands);
    default:                       return 0;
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
int16_t ai_run_action(int16_t opcode, const uint16_t *operands)
{
    uint8_t command[AI_ACTION_BYTES];
    volatile uint8_t *at = command;      /* byte stores: GCC 16 can join a pointer word's two into one word store at an
                                          * odd offset, an address error on a 68000 (the Hatari smoke run, batch 160) */
    uint16_t count = (uint16_t)opcode < AI_ACT_NONE ? ACTION_OPERANDS[opcode] : 0;
    if (!count)
        opcode = AI_ACT_NONE;
    *at++ = (uint8_t)opcode;
    for (uint16_t n = 0; n < count; n++)
        *at++ = (uint8_t)operands[n];
    if (opcode == AI_ACT_MOVE)
        for (uint16_t word = 0; word < AI_PATH_POINTER_WORDS; word++) {
            *at++ = (uint8_t)(operands[count + word] >> 8);
            *at++ = (uint8_t)operands[count + word];
        }
    int16_t verdict = (int16_t)run_ai_command(command);
    if (game_halted())
        return verdict;
    redraw_board();
    return verdict;
}
