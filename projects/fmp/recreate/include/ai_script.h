/* The computer player's command lists, unit lists and path tracing (src/ai_script.c), native: lists, maps and hex
 * lists are pointers (a map a word per hex, a hex list {col, row} word pairs). */
#ifndef FMP_AI_SCRIPT_H
#define FMP_AI_SCRIPT_H

#include <stdint.h>

#include "fmp.h"

/* A command list: entries {opcode byte, operand bytes}, each ai_command_sizes[opcode] bytes long (the
 * opcode included), ended by a 0 opcode. Opcode 1 is an ore haul (8 bytes), 2 a weather layer's errand
 * (5); 0 is 1 byte; most others have size 0 (13, 14 and 17 do not, ai_script.c), and a list holding one cannot be
 * walked. */
#define AI_COMMAND_SIZE_WORDS 25         /* ai_command_sizes: up to ai_kind_unit_values */
extern const int16_t ai_command_sizes[AI_COMMAND_SIZE_WORDS];   /* $29E34: per opcode, a signed word */
#define AI_COMMAND_END      0
#define AI_COMMAND_ROOM     0xfa         /* append refuses past 250 bytes of entries */

/* A unit list: 73 unit numbers (player_unit_lists), 0 for an empty slot. */
#define UNIT_LIST_LEN       0x49

/* trace_path's maps: one signed word per hex, hex = col * BOARD_ROWS + row (fmp.h). */
extern int16_t path_steps;                       /* $2B1C2: the traced path's length */
#define PATH_STEPS          FMP_ADDR(0x2b1c2u)    /* ...the same word, for the image-model code */

#define ORE_BLOCKING_FLAGS  FMP_ADDR(0x290f0u)   /* unit_terrain_masks[TANK], read as the bits that keep ore out of reach */

#define AI_LIST_CHANGED     FMP_ADDR(0x2baf0u)   /* word: set when a command list changed this turn */

/* ai_command_done $20AB4: drops the command just carried out and flags the change. */
void ai_command_done(uint8_t *list);

/* find_own_turret_hex $204B0: the first hex of a -1-terminated {col,row} list holding one of the player's
 * intact turrets, copied to out; 1 if found (unreferenced in the original). */
uint32_t find_own_turret_hex(int16_t player, const int16_t *hexes, int16_t *out);

/* ai_best_target $2052E: for each hex of the list, every reached cell of the cost map (cost != 32000) by cost +
 * distance; the cheapest's target hex goes to target_out and its cell to from_out (col, row words). Returns the
 * LAST cost + distance computed, as the original does (not the best). Defined only when some cell scores
 * below 32000: otherwise the original reads an uninitialised local and returns its caller's d7. */
int16_t ai_best_target(const int16_t *cost_map, const int16_t *hexes, int16_t *from_out, int16_t *target_out);

/* list_ore_hexes $1FF82: the ore hexes the current player may reach, as {col, row} word pairs; the count. */
int16_t list_ore_hexes(int16_t *out);

/* ai_plan_ore_run $205E0: command 2 {layer, ore col, ore row} for the current player's weather layer with the
 * cheapest path to a hex next to reachable ore; 0 when none can reach any. */
uint8_t *ai_plan_ore_run(uint8_t *list);
#define AI_ORE_RUN          2            /* the weather layer's errand opcode */
#define AI_ORE_HAUL         1            /* a carrier's ore haul opcode {carrier, astronef, ore col, ore row, home col, home row, loaded} */
#define ORE_HEXES_MAX       100          /* list_ore_hexes' room in its caller's frame: {col, row} word pairs */
#define HEX_PAIR_BYTES      4
#define NEIGHBOUR_LIST_BYTES 84          /* neighbour_list's room in its caller's frame */
#define ORE_RUN_NO_COST     30000        /* the best cost before any layer is tried */
/* find_ai_command $1FE60: the first entry of `list` with that opcode, or 0. */
uint8_t *find_ai_command(uint8_t *list, uint16_t opcode);

/* append_ai_command $1FE9E: appends {opcode, low byte of each operand word} at the end of `list` and
 * returns the new entry, or 0 when it would not fit. The original takes the operands as C varargs
 * words; `operands` holds as many as the opcode's size needs. */
uint8_t *append_ai_command(uint8_t *list, uint16_t opcode, const uint16_t *operands);

/* drop_first_ai_command $1FF1E: removes the first entry, moving the rest (terminator included) down. */
void drop_first_ai_command(uint8_t *list);

/* first_unit_of_type_in_list $1F670: the first unit number in the list whose record has that type,
 * else 0. */
int16_t first_unit_of_type_in_list(int16_t type, const uint8_t *list);

/* remove_from_unit_list $1F6B8: zeroes every entry equal to unit_no (the original returns 0). */
void remove_from_unit_list(uint16_t unit_no, uint8_t *list);

/* trace_path $20408: follows from_map back from `hex`, cut to max_steps, and writes the path as column
 * and row bytes into cols[0..steps] / rows[0..steps], the search's start first; path_steps = steps. */
void trace_path(const int16_t *cost_map, const int16_t *from_map, int16_t hex, uint8_t *cols, uint8_t *rows, int16_t max_steps);

void ai_move_barge(uint8_t *unit, int16_t unit_no, int16_t steps, int16_t animate, const uint8_t *cols,
                   const uint8_t *rows);                                              /* $200D2 */
void ai_move_unit_along(uint8_t *unit, int16_t unit_no, int16_t steps, int16_t animate, const uint8_t *cols,
                        const uint8_t *rows);                                         /* $2030E */

/* run_ai_command's commands: {opcode byte, operand bytes} (a different opcode space from the plan lists above) */
enum ai_action {
    AI_ACT_MOVE,                 /* unit, steps, then the path's cols and rows pointers (4 bytes each) */
    AI_ACT_UNLOAD,               /* carrier, item, col, row */
    AI_ACT_LOAD,                 /* transporter, col, row */
    AI_ACT_UNUSED,               /* no handler: refused */
    AI_ACT_FIRE,                 /* col, row, shooter, shooter */
    AI_ACT_TAKE_OVER,            /* unit, player, slot */
    AI_ACT_REPAIR_TURRET,        /* turret */
    AI_ACT_BUILD,                /* builder, col, row, type */
    AI_ACT_CAPTURE_ASTRONEF,     /* astronef, new owner, loser */
    AI_ACT_PLACE_BARGE,          /* carrier, barge, col, row, col2, row2 */
    AI_ACT_NONE                  /* what ai_run_action makes of an opcode it carries no operands for */
};
#define AI_FIRE_COST        2            /* action points */
#define AI_FIRE_SHOOTERS    2
#define AI_REPAIR_COST      2

/* run_ai_command $1F6E8: carries out the command at `command`; 1 when done, 0 when refused (or by design, see the C) */
uint32_t run_ai_command(const uint8_t *command);

/* ai_run_action $2000C: action `opcode` built from its operand words and carried out at once (varargs in the
 * original: AI_ACT_MOVE's path pointers follow its two operands as longs, two words each); then redraw_board */
int16_t ai_run_action(int16_t opcode, const uint16_t *operands);

#endif
