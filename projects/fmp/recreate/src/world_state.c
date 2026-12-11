/* The world state's native definitions (include/world_state.h), each pinned at the original's address. The undeclared
 * globals above the original's BSS are zero when the program loads (atari/splice/splice.py, point 1), and so are these;
 * the tide's terrain table is the original's DATA, word for word. */
#include "world_state.h"
#include "fmp_at.h"
#include "players.h"

FMP_AT(0x2a940) uint8_t *unit_table;
FMP_AT(0x2ac16) uint8_t *unit_map;
FMP_AT(0x2ac1e) uint8_t *pontoon_map;
FMP_AT(0x2ac22) uint8_t *zone_overlay_map;
FMP_AT(0x2ab5c) uint8_t *map_normal;
FMP_AT(0x2ab60) uint8_t *map_current;
FMP_AT(0x2b19c) uint8_t *landing_zone_map;
FMP_AT(0x2ab5a) int16_t tide;
FMP_AT(0x2aaa4) int16_t player_hold_counts[MAX_PLAYERS + 1];
FMP_AT(0x2abb4) int16_t player_astronef[MAX_PLAYERS + 1];
FMP_AT(0x2aefa) int16_t ore_aboard[MAX_PLAYERS + 1];
FMP_AT(0x2ac1a) uint16_t *hex_flags;
FMP_AT(0x2ab6c) int16_t view_row;
FMP_AT(0x2ab6e) int16_t view_col;
FMP_AT(0x2a944) uint8_t *unit_first;
FMP_AT(0x2aa90) uint8_t *player_unit_lists[MAX_PLAYERS + 1];
FMP_AT(0x2ab96) int16_t player_turrets[MAX_PLAYERS + 1][TURRETS_PER_ASTRONEF];
FMP_AT(0x2ab80) int16_t player_active[MAX_PLAYERS + 1];
FMP_AT(0x2abd4) int16_t num_players;
FMP_AT(0x2ae0e) uint16_t player_bit[MAX_PLAYERS + 1];
FMP_AT(0x2ac76) uint8_t *ai_hex_scores[MAX_PLAYERS + 1];
/* each slot as the original holds it before set-up: a NUL, thirty spaces, a NUL */
#define PLAYER_NAME_BLANK   "\0                              "
FMP_AT(0x29104) char player_names[MAX_PLAYERS + 1][PLAYER_NAME_BYTES] = {
    PLAYER_NAME_BLANK, PLAYER_NAME_BLANK, PLAYER_NAME_BLANK, PLAYER_NAME_BLANK, PLAYER_NAME_BLANK,
};
FMP_AT(0x2ac14) int16_t game_over;
FMP_AT(0x2ab8c) int16_t player_is_computer[MAX_PLAYERS + 1];
FMP_AT(0x2abd8) int16_t turn_number;
FMP_AT(0x2abda) uint8_t tide_schedule[TIDE_SCHEDULE_TURNS];
FMP_AT(0x2ac08) int16_t saved_action_points[MAX_PLAYERS + 1];
FMP_AT(0x2ac26) int16_t alliance_matrix[MAX_PLAYERS + 1][ALLIANCE_ROW_WORDS];
FMP_AT(0x2ac8a) uint8_t *ai_commands[MAX_PLAYERS + 1];
FMP_AT(0x2ad4e) uint8_t *save_buffer;
FMP_AT(0x2ad56) uint8_t *emblem_sprites;
FMP_AT(0x2ad5a) int16_t owned_astronef_slots[MAX_PLAYERS + 1][OWNED_ASTRONEF_WORDS];
FMP_AT(0x2ad8c) uint8_t player_view_state[MAX_PLAYERS + 1][PLAYER_VIEW_RECORD];
FMP_AT(0x2ae22) int16_t timer_running;
FMP_AT(0x2ae28) int16_t time_limit;
FMP_AT(0x2abfe) int16_t player_astronefs_owned[MAX_PLAYERS + 1];
FMP_AT(0x2ac9e) int16_t player_units_aboard[MAX_PLAYERS + 1];
FMP_AT(0x2aca8) int16_t player_ore_aboard[MAX_PLAYERS + 1];
FMP_AT(0x2ab74) int16_t current_player;
FMP_AT(0x29478) int16_t player_colours[MAX_PLAYERS + 1] = {0, 12, 11, 10, 1};
FMP_AT(0x2ae42) int16_t astronef_owner_at_start[MAX_PLAYERS + 1];
FMP_AT(0x2ae68) uint8_t path_cols[PATH_BYTES];
FMP_AT(0x2aea4) uint8_t path_rows[PATH_BYTES];
/* the original's words, up to the overview's zone colours */
FMP_AT(0x296d6) const int16_t unit_sprite_dy[UNIT_SPRITE_DY_WORDS] = {
    4, 9, 4, 4, 9, 3, 7, 6, 6, 9, 6, 5, 9, 6, 5, 4, 5, 10, 5, 3, 10, 6, 4, 3, 7, 7, 7, 7, 7, 7, 7, 7,
    5, 3, 3, 3, 3, 4, 4, 4, 1, 1, 1, 1, 2, 2, 1, 2, 5, 3, 3, 4, 4, 4, 2, 4, 8, 0, 0, 0, 0, 0, 0, 0,
};
FMP_AT(0x2ae38) int16_t view_all_kinds;
FMP_AT(0x2ae3a) int16_t view_kinds;
FMP_AT(0x2ae3c) int16_t minimap_kinds;
FMP_AT(0x2ae3e) int16_t view_hex_marks;
FMP_AT(0x2abd2) int16_t minimap_show_zones;
FMP_AT(0x2ae40) int16_t view_players;
FMP_AT(0x2abf8) int16_t panel_buttons_enabled;
FMP_AT(0x2ae34) volatile int16_t timer_event;
FMP_AT(0x2ae30) volatile int32_t turn_countdown;
FMP_AT(0x2ae18) int16_t astronef_chosen[MAX_PLAYERS + 1];
FMP_AT(0x2ac12) int16_t action_points;
FMP_AT(0x2ae04) int16_t other_players_bits[MAX_PLAYERS + 1];
FMP_AT(0x290ee) uint16_t unit_terrain_masks[UNIT_TYPE_COUNT] = {0, 2, 6, 5, 7, 2, 5, 2, 0, 7, 0};
FMP_AT(0x2ae54) int16_t fire_active;
FMP_AT(0x2ae56) int16_t fire_step;
FMP_AT(0x2ae58) int16_t fire_col;
FMP_AT(0x2ae5a) int16_t fire_row;
FMP_AT(0x2ae5c) int16_t fire_victim;
FMP_AT(0x2ae5e) int16_t fire_victim_row;
FMP_AT(0x2ae60) int16_t fire_victim_col;
FMP_AT(0x2aef2) int16_t fire_timer;
FMP_AT(0x2abf4) int16_t computer_view_shown;
FMP_AT(0x2b264) uint8_t *ai_graph_neighbours[AI_MOVE_CLASSES];
FMP_AT(0x2b11c) int16_t reserve_has_tank;
FMP_AT(0x2b11e) int16_t reserve_has_pontoon;
FMP_AT(0x2b120) int16_t reserve_has_crab;
FMP_AT(0x2ae26) volatile int16_t timer_seconds;
FMP_AT(0x2ae2a) volatile int16_t timer_minutes;
FMP_AT(0x2ae2c) volatile int16_t timer_tens;
FMP_AT(0x2ae62) int16_t pending_move_cost;
FMP_AT(0x2abfc) int16_t bonus_action_points;
FMP_AT(0x2abfa) int16_t action_points_spent;
FMP_AT(0x2ae36) int16_t action_mode;
FMP_AT(0x2acb2) int16_t ore_tally_only;
FMP_AT(0x2ab76) int16_t turrets_left[MAX_PLAYERS + 1];
FMP_AT(0x2ab56) uint8_t *hex_overlay_bank;
FMP_AT(0x2acb4) int16_t hex_overlay_on;
FMP_AT(0x2abd6) int16_t status_panel_shown;
FMP_AT(0x2ad48) int16_t panel_x;
FMP_AT(0x2ad46) int16_t panel_y;
FMP_AT(0x2aee2) int16_t *unit_panel_rects;
FMP_AT(0x2a9ec) const int16_t *active_buttons;
FMP_AT(0x2ae66) int16_t list_force_scroll_down;
FMP_AT(0x2ae64) int16_t list_force_scroll_up;
FMP_AT(0x2abc8) int16_t player_landing_site[MAX_PLAYERS + 1];
FMP_AT(0x2abf6) volatile int16_t skip_requested;
FMP_AT(0x2b270) uint8_t *ai_graph_neighbours_2[AI_MOVE_CLASSES];
FMP_AT(0x2ba74) struct ai_plan capture_plan;
FMP_AT(0x2ba92) struct ai_plan shot_plan;
FMP_AT(0x2babc) const int16_t *ai_unit_values;
FMP_AT(0x2bac0) const int16_t *ai_type_values;
FMP_AT(0x2bac4) int16_t blink_phase;
FMP_AT(0x2baf0) int16_t ai_list_changed;
FMP_AT(0x2baf2) int16_t ai_tanks;
FMP_AT(0x2baf4) int16_t ai_crabs;
FMP_AT(0x2baf6) int16_t ai_layers;
FMP_AT(0x2baf8) int16_t ai_boats;
FMP_AT(0x2bafa) int16_t ai_super_tanks;
FMP_AT(0x2bafc) int16_t ai_barges;
FMP_AT(0x2bafe) int16_t ai_astronefs;
FMP_AT(0x2bb00) int16_t ai_haul_stop;
FMP_AT(0x2ae50) int16_t selected_unit;
FMP_AT(0x2ae52) int16_t carried_item;
FMP_AT(0x2aef4) int16_t carried_from;
FMP_AT(0x2aef6) int16_t carried_row;
FMP_AT(0x2aef8) int16_t carried_col;
FMP_AT(0x2b1ce) int16_t carried_facing;
FMP_AT(0x2a94c) int16_t near_ring_hexes[RING_HEX_WORDS];
FMP_AT(0x2a99c) int16_t turret_ring_hexes[RING_HEX_WORDS];
FMP_AT(0x2ae24) volatile int16_t second_ticks;
FMP_AT(0x2ae2e) int16_t timer_unused;
FMP_AT(0x2ab44) volatile uint32_t timer_ticks;
FMP_AT(0x2abbe) int16_t deploy_by_hand[MAX_PLAYERS + 1];
FMP_AT(0x2acb6) int16_t game_setting_c;
FMP_AT(0x2acb8) int16_t game_setting_d;
FMP_AT(0x2ad52) uint16_t *hex_flags_scratch;

/* the original's words: directions 0..5 go, from an even column, to rows +1 +1 +1 0 -1 0 and columns -1 0 +1 +1 0 -1;
 * an odd column's rows are one less where the column changes */
FMP_AT(0x29082) const int16_t hex_step_table[HEX_STEP_TABLES][HEX_DIRECTIONS] = {
    [HEX_STEP_ROW_EVEN] = {1, 1, 1, 0, -1, 0},
    [HEX_STEP_COL] = {-1, 0, 1, 1, 0, -1},
    [HEX_STEP_ROW_ODD] = {0, 1, 0, -1, -1, -1},
};

/* the six words after the odd rows: no routine names them (they read as a column's deltas again); only a stray
 * direction or terrain value reads them, as the original's out-of-range index does */
FMP_AT(0x290a6) const int16_t hex_step_spare[HEX_DIRECTIONS] = {-1, 0, 1, 1, 0, -1};

/* per tide (normal, low, high), the hex_flags apply_tide_to_board gives each terrain class 0-4: the original's words
 * (names.txt, tide_terrain_table) -- class 1 always water, class 2 a mountain's, classes 3 and 4 change with the tide */
FMP_AT(0x290b2) const int16_t tide_terrain_table[TIDES * TERRAIN_CLASS_COUNT] = {
    HEX_FLAGS_LAND, HEX_FLAGS_WATER, HEX_MOUNTAIN, HEX_FLAGS_LAND, HEX_FLAGS_WATER,    /* normal */
    HEX_FLAGS_LAND, HEX_FLAGS_WATER, HEX_MOUNTAIN, HEX_FLAGS_LAND, HEX_FLAGS_LAND,     /* low */
    HEX_FLAGS_LAND, HEX_FLAGS_WATER, HEX_MOUNTAIN, HEX_FLAGS_WATER, HEX_FLAGS_WATER,   /* high */
};
