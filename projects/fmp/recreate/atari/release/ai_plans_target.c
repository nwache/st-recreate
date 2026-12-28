/* The computer's planners on random boards, for atari/release/test_ai_plans.py: cross-compiled, linked with the release's
 * own objects and run on the 68000 emulator, one call at a time (tools/recreate_kit/oracle/emu.py run_bench). Python
 * loads a saved game, bench_board makes a board of it, and the planners are then called one by one. No TOS call here or in
 * what it calls. */
#include "machine.h"
#include "world_state.h"
#include "players.h"
#include "pathfind.h"
#include "misc.h"
#include "ai_script.h"
#include "crt0.h"
#include "hex.h"
#include "turn.h"
#include "sprites.h"

#define MOVED_NEAR          4                    /* a unit moved lands within so many columns and rows of an enemy's */
#define MOVE_TRIES          20
#define UNITS_MOVED         24                   /* at most, a board */
#define MOST_POINTS         25                   /* what a turn's points rarely pass */

struct bench {
    uint8_t *memory;                             /* the arena the game's Mallocs would come from (cleared) */
    const uint8_t *game;                         /* a saved game's file */
    uint8_t *maps[TIDES];                        /* maree.pak's three tide maps, unpacked */
    uint32_t seed;
    struct ai_plan plan;                         /* ai_plan_astronef_capture's, bench_choose_move's */
};

static uint32_t random_state;

static int16_t below(int16_t limit)              /* xorshift32: 0..limit - 1, by shifts and a word divide */
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return (int16_t)((uint16_t)(random_state >> 8) % (uint16_t)limit);
}

static uint8_t *take(struct bench *bench, uint32_t bytes)
{
    uint8_t *block = bench->memory;
    bench->memory += bytes;
    return block;
}

/* the blocks game_main and alloc_path_maps Malloc for the board and the planners */
static void lay_out(struct bench *bench)
{
    unit_map = take(bench, BOARD_HEXES);
    pontoon_map = take(bench, BOARD_HEXES);
    hex_flags = (uint16_t *)take(bench, BOARD_HEXES * HEX_FLAG_BYTES);
    hex_flags_scratch = (uint16_t *)take(bench, BOARD_HEXES * HEX_FLAG_BYTES);
    zone_overlay_map = (uint8_t *)hex_flags_scratch;
    unit_table = take(bench, UNIT_TABLE_SAVE_BYTES);
    unit_first = unit_table + UNIT_RECORD_BYTES;
    save_buffer = take(bench, SAVE_BUFFER_BYTES);
    int16_t **const maps[] = {&path_cost_map, &path_from_map, &path_queue, &path_map_3, &path_map_4};
    for (unsigned map = 0; map < sizeof maps / sizeof maps[0]; map++)
        *maps[map] = (int16_t *)take(bench, PATH_MAP_BYTES);
    for (int class = 0; class < AI_MOVE_CLASSES; class++) {
        ai_graph_list_ends[class] = (int16_t *)take(bench, LIST_END_MAP_BYTES);
        ai_graph_list_ends_2[class] = (int16_t *)take(bench, LIST_END_MAP_BYTES);
        ai_graph_neighbours[class] = take(bench, AI_GRAPH_SLOTS_BYTES);
        ai_graph_neighbours_2[class] = take(bench, AI_GRAPH_SLOTS_BYTES);
    }
    for (int player = 1; player <= MAX_PLAYERS; player++) {
        ai_hex_scores[player] = take(bench, BOARD_HEXES);
        player_unit_lists[player] = take(bench, UNIT_LIST_LEN + 1);
        ai_commands[player] = take(bench, AI_COMMANDS_BYTES);
    }
}

/* one of the units on the board that move, onto a free hex near one of another player's: the fights the planners weigh */
static void move_near_an_enemy(void)
{
    uint8_t *unit = unit_record_at((int16_t)(1 + below(UNIT_COUNT - 1)));
    const uint8_t *enemy = unit_record_at((int16_t)(1 + below(UNIT_COUNT - 1)));
    uint8_t type = unit[UNIT_TYPE];
    if (!unit[UNIT_OWNER] || !enemy[UNIT_OWNER] || enemy[UNIT_OWNER] == unit[UNIT_OWNER] || (unit[UNIT_FLAGS] | enemy[UNIT_FLAGS]) & FLAG_CARRIED
        || type == TURRET || type == ASTRONEF || type == BARGE || type == PONTOON)
        return;
    int16_t col = (int16_t)((int8_t)enemy[UNIT_COL] + below(2 * MOVED_NEAR + 1) - MOVED_NEAR);
    int16_t row = (int16_t)((int8_t)enemy[UNIT_ROW] + below(2 * MOVED_NEAR + 1) - MOVED_NEAR);
    if (!hex_on_board(col, row) || unit_map[board_index(col, row)])
        return;
    uint8_t *from = &unit_map[board_index((int8_t)unit[UNIT_COL], (int8_t)unit[UNIT_ROW])];
    unit_map[board_index(col, row)] = *from;
    *from = 0;
    unit[UNIT_COL] = (uint8_t)col, unit[UNIT_ROW] = (uint8_t)row;
}

/* transfer_game_file's parts the planners read (src/disk.c GAME_FILE_PARTS), out of the file's bytes */
static void load_game(const uint8_t *at)
{
    const struct { void *at; uint32_t bytes; } parts[] = {
        {&num_players, sizeof num_players}, {&turn_number, sizeof turn_number}, {tide_schedule, sizeof tide_schedule},
        {player_astronef, sizeof player_astronef}, {player_turrets, sizeof player_turrets},
        {0, MAX_PLAYERS * PLAYER_NAME_BYTES}, {&time_limit, sizeof time_limit}, {player_is_computer, sizeof player_is_computer},
        {0, EMBLEM_BANK_BYTES}, {save_buffer, SAVE_BUFFER_BYTES},
    };
    for (unsigned part = 0; part < sizeof parts / sizeof parts[0]; at += parts[part++].bytes)
        if (parts[part].at)
            crt_memmove(at, parts[part].at, (uint16_t)parts[part].bytes);
    unpack_game_state();
}

/* all but one of the player's shooters stuck, those aboard gone: with its turrets, enough for a shot and too few for a capture */
static void leave_one_shooter(void)
{
    int kept = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++) {
        uint8_t *unit = unit_record_at(n);
        if (unit[UNIT_OWNER] != (uint16_t)current_player || unit[UNIT_TYPE] < TANK || unit[UNIT_TYPE] > BOAT)
            continue;
        if (unit[UNIT_FLAGS] & FLAG_CARRIED)
            unit[UNIT_OWNER] = 0;
        else if (!(unit[UNIT_FLAGS] & FLAG_STUCK) && kept++)
            unit[UNIT_FLAGS] = FLAG_STUCK;
    }
}

/* the saved game's board, then by the seed: who plays, as which kind of computer, with how many points, at which tide;
 * units moved into fights, shots spent and turrets destroyed; one board in four with a single shooter free */
void bench_board(struct bench *bench)
{
    random_state = bench->seed;
    lay_out(bench);
    map_normal = bench->maps[0], map_low = bench->maps[1], map_high = bench->maps[2];
    init_player_bits();
    load_game(bench->game);
    current_player = (int16_t)(1 + below(num_players));
    int16_t kind = below(AI_KINDS);
    ai_unit_values = ai_kind_unit_values[kind];
    ai_type_values = ai_kind_type_values[kind];
    action_points = (int16_t)(below(4) ? 8 + below(MOST_POINTS - 8) : below(8));
    tide = below(TIDES);
    map_current = bench->maps[tide];
    for (int16_t moves = below(UNITS_MOVED * MOVE_TRIES); moves > 0; moves--)
        move_near_an_enemy();
    int16_t razed = below(MAX_PLAYERS + 1);      /* 0: none; else a player's astronef may be taken */
    for (int16_t n = 1; n < UNIT_COUNT; n++) {
        uint8_t *unit = unit_record_at(n);
        if (unit[UNIT_TYPE] == TURRET && unit[UNIT_OWNER] && (unit[UNIT_OWNER] == (uint16_t)razed || !below(6)))
            unit[UNIT_FLAGS] |= FLAG_DESTROYED;
        else if (unit[UNIT_OWNER] && !below(8))
            unit[UNIT_SHOTS] = 0;
    }
    apply_tide_to_board();
    for (int16_t player = 1; player <= num_players; player++)
        update_unit_stuck_flags(player);
    if (!below(4))
        leave_one_shooter();
}

/* ai_choose_astronef_move's mode 0 over the hexes around every astronef: ai_return_to_astronefs' call */
int16_t bench_choose_move(struct bench *bench)
{
    int16_t hexes[MAX_PLAYERS * TURRETS_PER_ASTRONEF * HEX_DIRECTIONS * 2 + 1], astronefs[MAX_PLAYERS * TURRETS_PER_ASTRONEF * HEX_DIRECTIONS];
    int16_t *ring = hexes, *astronef = astronefs;
    hexes[0] = (int16_t)HEX_LIST_END;
    for (int16_t player = 1; player <= num_players; player++) {
        unit_neighbour_hexes(unit_record_at(player_astronef[player]), ring, 1);
        for (; ring[0] >= 0; ring += 2)
            *astronef++ = player_astronef[player];
    }
    ai_build_move_graphs();
    return ai_choose_astronef_move(&bench->plan, hexes, astronefs, 0);
}
