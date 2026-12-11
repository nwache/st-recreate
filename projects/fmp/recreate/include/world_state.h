/* The game's world state as native C data (the native rewrite, STATUS.md "step 4"): the board maps, the unit table and
 * the per-player words the native modules read. Each is defined once, in src/world_state.c, pinned at its original
 * address (include/fmp_at.h): the splice links it there, where the code still on the image model reads the same bytes
 * through FMP_ADDR, and checks its initial bytes against the original's. Words and pointers are the 68000's own, big
 * endian, as the image model reads them with be16 / be32. */
#ifndef FMP_WORLD_STATE_H
#define FMP_WORLD_STATE_H

#include <stdint.h>

#include "fmp.h"

#define TIDES               3                    /* normal, low, high */
#define TERRAIN_CLASS_COUNT 5                    /* the classes terrain_class returns */
#define HEX_DIRECTIONS      6                    /* a hex's neighbours, direction 0..5 */
#define TURRETS_PER_ASTRONEF 3
#define AI_MOVE_CLASSES     3                    /* tank-like, super-tank-like, boat-like */

extern uint8_t *unit_table;                      /* $2A940: record 0 of the unit records (UNIT_TABLE_PTR) */
extern uint8_t *unit_map;                        /* $2AC16: a byte per hex, the unit (or ore item) on it */
extern uint8_t *pontoon_map;                     /* $2AC1E: a byte per hex, the pontoon on it */
extern uint8_t *zone_overlay_map;                /* $2AC22: a byte per hex, the landing zone overlay */
extern uint8_t *map_normal;                      /* $2AB5C: a byte per hex, the terrain at normal tide */
extern uint8_t *map_current;                     /* $2AB60: a byte per hex, the terrain at the current tide */
extern uint8_t *landing_zone_map;                /* $2B19C: a byte per hex, the player whose landing zone it is */
extern int16_t tide;                             /* $2AB5A: 0 normal, 1 low, 2 high */
extern int16_t player_hold_counts[MAX_PLAYERS + 1];   /* $2AAA4: the units in each slot's hold list */
extern int16_t player_astronef[MAX_PLAYERS + 1];      /* $2ABB4: each slot's astronef, a unit number */
extern int16_t ore_aboard[MAX_PLAYERS + 1];           /* $2AEFA: the ore each slot's hold carries */
extern const int16_t tide_terrain_table[TIDES * TERRAIN_CLASS_COUNT];   /* $290B2: [tide][class] -> hex_flags */
extern uint16_t *hex_flags;                      /* $2AC1A: a word per hex, its terrain, zone and off-board bits */
extern int16_t view_row;                         /* $2AB6C: the board view's first row */
extern int16_t view_col;                         /* $2AB6E: ...and its first column */
extern uint8_t *unit_first;                      /* $2A944: record 1 (UNIT_FIRST_PTR) */
extern uint8_t *player_unit_lists[MAX_PLAYERS + 1];   /* $2AA90: each slot's 73-byte hold list */
extern int16_t player_turrets[MAX_PLAYERS + 1][TURRETS_PER_ASTRONEF]; /* $2AB96: each slot's astronef's three turret units */
extern int16_t player_active[MAX_PLAYERS + 1];        /* $2AB80: the slot still plays */
extern int16_t num_players;                      /* $2ABD4 */
extern uint16_t player_bit[MAX_PLAYERS + 1];          /* $2AE0E: each slot's own hex_flags bit, 0x10 << (p - 1) */
extern uint8_t *ai_hex_scores[MAX_PLAYERS + 1];       /* $2AC76: each slot's byte-per-hex map (fire coverage counts) */
#define PLAYER_NAME_SHIFT   5
#define PLAYER_NAME_BYTES   (1 << PLAYER_NAME_SHIFT)
extern char player_names[MAX_PLAYERS + 1][PLAYER_NAME_BYTES];   /* $29104: each player's name (PLAYER_NAMES) */
#define TIDE_SCHEDULE_TURNS 26
#define ALLIANCE_ROW_WORDS  8                    /* alliance_matrix: a row of 16 bytes per player */
#define OWNED_ASTRONEF_WORDS 5                   /* owned_astronef_slots: five words a row (fifty bytes) */
#define PLAYER_VIEW_RECORD  24                   /* player_view_state: a player's panel, view and selection */
extern int16_t player_is_computer[MAX_PLAYERS + 1];   /* $2AB8C: 0 human, 1-6 a computer kind (PLAYER_KIND) */
extern int16_t turn_number;                      /* $2ABD8 */
extern uint8_t tide_schedule[TIDE_SCHEDULE_TURNS];    /* $2ABDA: each turn's tide */
extern int16_t saved_action_points[MAX_PLAYERS + 1];  /* $2AC08: points carried to the player's next turn */
extern int16_t alliance_matrix[MAX_PLAYERS + 1][ALLIANCE_ROW_WORDS];   /* $2AC26: [p][q] nonzero, p and q allied */
extern uint8_t *ai_commands[MAX_PLAYERS + 1];    /* $2AC8A: each player's command list */
extern uint8_t *save_buffer;                     /* $2AD4E: where a saved game's state is packed */
extern uint8_t *emblem_sprites;                  /* $2AD56: the player slots' emblem bank */
extern int16_t owned_astronef_slots[MAX_PLAYERS + 1][OWNED_ASTRONEF_WORDS];   /* $2AD5A */
extern uint8_t player_view_state[MAX_PLAYERS + 1][PLAYER_VIEW_RECORD];    /* $2AD8C */
extern int16_t timer_running;                    /* $2AE22: the turn timer counts */
extern int16_t time_limit;                       /* $2AE28: minutes per turn */
extern int16_t game_over;                        /* $2AC14: nonzero once the game is over */
extern int16_t player_astronefs_owned[MAX_PLAYERS + 1];   /* $2ABFE: the astronefs each player holds */
extern int16_t player_units_aboard[MAX_PLAYERS + 1];      /* $2AC9E: units already lifted off */
extern int16_t player_ore_aboard[MAX_PLAYERS + 1];        /* $2ACA8: ore already lifted off */
extern int16_t current_player;                   /* $2AB74: whose turn it is (CURRENT_PLAYER) */
extern int16_t player_colours[MAX_PLAYERS + 1];  /* $29478: each slot's palette index (PLAYER_COLOURS) */
extern int16_t astronef_owner_at_start[MAX_PLAYERS + 1];  /* $2AE42: each astronef slot's owner as the turn began */
#define PATH_BYTES          60                   /* path_cols / path_rows: a byte per step */
extern uint8_t path_cols[PATH_BYTES];            /* $2AE68: the planned path's columns (PATH_COLS) ... */
extern uint8_t path_rows[PATH_BYTES];            /* $2AEA4: ...and rows (PATH_ROWS) */
#define UNIT_SPRITE_DY_WORDS 64                  /* unit_sprite_dy: up to minimap_zone_colours (the code reads 38 and 56 too) */
extern const int16_t unit_sprite_dy[UNIT_SPRITE_DY_WORDS];   /* $296D6: per unit sprite, its drop in a panel */
/* the view's selections, which a player's view state keeps (player_view_state) */
extern int16_t view_all_kinds;                   /* $2AE38: the minimap shows every kind (VIEW_STATE_A) */
extern int16_t view_kinds;                       /* $2AE3A: the kinds chosen, legend_kind_bits (VIEW_STATE_B) */
extern int16_t minimap_kinds;                    /* $2AE3C: the kinds the minimap shows now (VIEW_STATE_C) */
extern int16_t view_hex_marks;                   /* $2AE3E: the chosen players' hexes marked (VIEW_STATE_D) */
extern int16_t minimap_show_zones;               /* $2ABD2: landing zones instead of terrain (VIEW_STATE_E) */
extern int16_t view_players;                     /* $2AE40: the players chosen, a bit each from bit 0 (VIEW_STATE_F) */
extern int16_t panel_buttons_enabled;            /* $2ABF8: the button rows that respond (PANEL_BUTTONS_ENABLED) */
extern volatile int16_t timer_event;             /* $2AE34: the countdown ran out (2: game.c's Timer C handler), or a look ended (1) */
extern volatile int32_t turn_countdown;          /* $2AE30: Timer C ticks left in the turn (game.c's handler counts it down) */
extern int16_t astronef_chosen[MAX_PLAYERS + 1];  /* $2AE18: the player's astronef slot is chosen to take off (ASTRONEF_CHOSEN) */
extern int16_t action_points;                    /* $2AC12: the current player's points left (ACTION_POINTS) */
extern int16_t other_players_bits[MAX_PLAYERS + 1];   /* $2AE04: per player, the other players' hex_flags bits */
#define UNIT_TYPE_COUNT     11                   /* unit_terrain_masks: types 0..10, up to player_names */
extern uint16_t unit_terrain_masks[UNIT_TYPE_COUNT];   /* $290EE: per type, the hex_flags bits it may not stand on (not const:
                                                        * gen_batch6 varies it) */
/* the shot fire_at_target sets up, which the turn animates */
extern int16_t fire_active;                      /* $2AE54: a shot is under way */
extern int16_t fire_step;                        /* $2AE56: its animation step, from FIRE_STEP_START */
extern int16_t fire_col, fire_row;               /* $2AE58, $2AE5A: the target hex */
extern int16_t fire_victim;                      /* $2AE5C: the ore item shot, 0 for a unit */
extern int16_t fire_victim_row, fire_victim_col; /* $2AE5E, $2AE60: the victim's hex */
extern int16_t fire_timer;                       /* $2AEF2: frames, from FIRE_TIMER_START */
extern int16_t computer_view_shown;              /* $2ABF4: the overview stands in for the board (COMPUTER_VIEW_SHOWN) */
extern uint8_t *ai_graph_neighbours[AI_MOVE_CLASSES];   /* $2B264: each class's move-graph neighbour slots */
/* what the reserve still holds unowned, count_reserve_units' flags (RESERVE_HAS_*) */
extern int16_t reserve_has_tank;                 /* $2B11C */
extern int16_t reserve_has_pontoon;              /* $2B11E */
extern int16_t reserve_has_crab;                 /* $2B120 */
/* the turn's time left as three digits (volatile: game.c's Timer C handler counts them down) */
extern volatile int16_t timer_seconds;           /* $2AE26 (TIMER_SECONDS) */
extern volatile int16_t timer_minutes;           /* $2AE2A (TIMER_MINUTES) */
extern volatile int16_t timer_tens;              /* $2AE2C: tens of seconds (TIMER_TENS) */
extern int16_t pending_move_cost;                /* $2AE62: the points the selected move would cost (PENDING_MOVE_COST) */
extern int16_t bonus_action_points;              /* $2ABFC: added to the points shown (BONUS_ACTION_POINTS) */
extern int16_t action_points_spent;              /* $2ABFA (ACTION_POINTS_SPENT) */
extern int16_t action_mode;                      /* $2AE36: the turn loop's mode, MODE_INFORMATION / MODE_MOVE (ACTION_MODE) */
extern int16_t ore_tally_only;                   /* $2ACB2: the astronef panel tallies the ore aboard alone, an icon beside
                                                  * it; the panel's button 9 toggles it (GAME_SETTING_A) */
extern int16_t turrets_left[MAX_PLAYERS + 1];    /* $2AB76: each slot's astronef's intact turrets (TURRETS_LEFT) */
extern uint8_t *hex_overlay_bank;                /* $2AB56: the one-tile bank start_game builds, drawn over each hex */
extern int16_t hex_overlay_on;                   /* $2ACB4: the overlay drawn (GAME_SETTING_B, HEX_OVERLAY_ON) */
extern int16_t status_panel_shown;               /* $2ABD6: the status panel is up (STATUS_PANEL_SHOWN) */
extern int16_t panel_x, panel_y;                 /* $2AD48, $2AD46: the status panel's corner (PANEL_X, PANEL_Y) */
extern int16_t *unit_panel_rects;                /* $2AEE2: the selected unit's panel rects, at the panel (UNIT_PANEL_RECTS_PTR) */
extern const int16_t *active_buttons;            /* $2A9EC: ...and their template at (0, 0) (ACTIVE_BUTTONS_PTR) */
extern int16_t list_force_scroll_down;           /* $2AE66: forces handle_unit_panel_click's scroll down (LIST_FORCE_SCROLL_DOWN) */
extern int16_t list_force_scroll_up;             /* $2AE64: ...and up (LIST_FORCE_SCROLL_UP) */
extern int16_t player_landing_site[MAX_PLAYERS + 1];   /* $2ABC8: the site each player landed on (PLAYER_LANDING_SITE) */
extern volatile int16_t skip_requested;          /* $2ABF6: game.c's Timer C handler sets it when SKIP_KEY is down */
extern uint8_t *ai_graph_neighbours_2[AI_MOVE_CLASSES];   /* $2B270: the second move graphs' neighbour slots */
/* an AI plan, as the ai_plan_* planners fill it (30 bytes; the 68000's two-byte alignment packs it as the original) */
struct ai_plan {
    int16_t score;                               /* +0: its cost (astronef capture, astronef move) or its score */
    int16_t target;                              /* +2: the unit it is against (or the astronef to board) */
    int16_t bonus;                               /* +4: the mountain bonus points (each costs a point) */
    uint8_t *unit;                               /* +6: the unit that carries it out */
    uint8_t *unit2;                              /* +0xa: a capture's or shot's second unit */
    int16_t col, row;                            /* +0xe: where the (first) unit goes */
    int16_t col2, row2;                          /* +0x12: ...and the second */
    int16_t from_col, from_row;                  /* +0x16: the hex the (first) unit sets out from */
    int16_t from2_col, from2_row;                /* +0x1a: ...and the second */
};
#ifdef FMP_TARGET                                /* the host library (kit harness) has 8-byte pointers */
_Static_assert(sizeof(struct ai_plan) == 30, "struct ai_plan: the original's 30-byte plan");
#endif
extern struct ai_plan capture_plan;              /* $2BA74: ai_try_capture's plan */
extern struct ai_plan shot_plan;                 /* $2BA92: ai_try_attack's plan */
extern const int16_t *ai_unit_values;            /* $2BABC: the computer kind's row of ai_kind_unit_values */
extern const int16_t *ai_type_values;            /* $2BAC0: ...and of ai_kind_type_values */
extern int16_t blink_phase;                      /* $2BAC4: blink_turn_marker's phase (BLINK_PHASE) */
/* the AI's counts for the turn: ai_count_units_by_type's, of the current player's units by type */
extern int16_t ai_list_changed;                  /* $2BAF0: a command list changed this turn */
extern int16_t ai_tanks, ai_crabs;               /* $2BAF2, $2BAF4 */
extern int16_t ai_layers, ai_boats;              /* $2BAF6, $2BAF8 */
extern int16_t ai_super_tanks, ai_barges;        /* $2BAFA, $2BAFC */
extern int16_t ai_astronefs;                     /* $2BAFE */
extern int16_t ai_haul_stop;                     /* $2BB00: no ore haul can go on this turn */
/* the selection and what it carries in move mode */
extern int16_t selected_unit;                    /* $2AE50: the unit whose action this is (SELECTED_UNIT) */
extern int16_t carried_item;                     /* $2AE52: the item (unit or ore) carried, 0 for none (CARRIED_ITEM) */
extern int16_t carried_from;                     /* $2AEF4: the unit it came out of, 0 when off the board (CARRIED_FROM) */
extern int16_t carried_row, carried_col;         /* $2AEF6, $2AEF8: ...and the hex it was taken from (CARRIED_ROW / _COL) */
extern int16_t carried_facing;                   /* $2B1CE: its facing when taken (CARRIED_FACING) */
#define RING_HEX_WORDS      40                   /* near_ring_hexes / turret_ring_hexes: 80 bytes each, {col, row} pairs */
extern int16_t near_ring_hexes[RING_HEX_WORDS];  /* $2A94C: the hexes around the selected unit (unit_neighbour_hexes, all) */
extern int16_t turret_ring_hexes[RING_HEX_WORDS];   /* $2A99C: ...with only intact turrets (TURRET_RING_HEXES) */
/* the turn clock's other words (volatile where game.c's Timer C handler writes them) */
extern volatile int16_t second_ticks;             /* $2AE24: Timer C ticks into the current second (TIMER_TICKS) */
extern int16_t timer_unused;                     /* $2AE2E: cleared with the clock, read by nothing (TIMER_UNUSED) */
extern volatile uint32_t timer_ticks;          /* $2AB44: Timer C interrupts counted (TIMER_C_COUNT) */
extern int16_t deploy_by_hand[MAX_PLAYERS + 1];  /* $2ABBE: 1 deploys a computer player by hand (DEPLOY_BY_HAND, LANDING_STATE) */
extern int16_t game_setting_c, game_setting_d;   /* $2ACB6, $2ACB8: the last two GAME_SETTING words (1, 190 at a new game) */
extern uint16_t *hex_flags_scratch;              /* $2AD52: a copy of hex_flags, a fire zone marked */

/* one step to a neighbour, by direction 0..5 (hex_step's three word tables, one after the other from $29082): the row
 * delta from an even column, the column delta, the row delta from an odd column */
enum { HEX_STEP_ROW_EVEN, HEX_STEP_COL, HEX_STEP_ROW_ODD, HEX_STEP_TABLES };
extern const int16_t hex_step_table[HEX_STEP_TABLES][HEX_DIRECTIONS];  /* $29082 */
extern const int16_t hex_step_spare[HEX_DIRECTIONS];   /* $290A6: the words after it, read only out of range */

/* a hex's index in the byte- and word-per-hex maps: column-major, BOARD_ROWS rows a column */
static inline int32_t board_index(int16_t col, int16_t row)
{
    return (int32_t)col * BOARD_ROWS + row;
}

/* unit record `unit_no` (the original's `ext.l; lsl.l #4; add.l unit_table`) */
static inline uint8_t *unit_record_at(int16_t unit_no)
{
    return unit_table + ((int32_t)unit_no << UNIT_RECORD_SHIFT);
}

/* address 0 as a base pointer: the empty asm hides the zero from GCC, which refuses a dereference through a constant
 * null base (-Warray-bounds) once it inlines one; it costs a register clear at most */
static inline uint8_t *zero_base(void)
{
    uint8_t *base;
    __asm__("" : "=r"(base) : "0"((uint8_t *)0));
    return base;
}

/* THE TRANSITION: native code calling a function still on the image model passes LEGACY_IMAGE. On the ST every
 * address is real and the image model's `image` is 0, so this is the same call the image-model callers make; it goes
 * once its callee turns native. */
#define LEGACY_IMAGE        zero_base()
/* ...and code still on the image model hands a native callee the word at `address` as a real pointer */
#define LEGACY_WORD(image, address) ((int16_t *)((image) + (address)))
/* ...and passes its own data to an image-model callee as the address that callee takes */
#define LEGACY_ADDRESS(pointer) ((uint32_t)(uintptr_t)(pointer))

#endif
