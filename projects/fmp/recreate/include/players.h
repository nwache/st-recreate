/* Per-player counters and turn bookkeeping (src/combat.c, setup.c, dialogs.c, game.c, ai_tactics.c). */
#ifndef FMP_PLAYERS_H
#define FMP_PLAYERS_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"
#include "menu.h"

#define PLAYER_TURRETS      FMP_ADDR(0x2ab96u)   /* 3 words per player (stride 6): the astronef's turret units */
#define PLAYER_TURRET_STRIDE (TURRETS_PER_ASTRONEF * 2)
#define PLAYER_ASTRONEF     FMP_ADDR(0x2abb4u)   /* word per player: the astronef's unit number */
#define SETUP_SLOTS         4
#define ASTRONEF_OWNER_AT_TURN_START FMP_ADDR(0x2ae42u)   /* word per player 0..num_players */
#define ACTION_POINTS_SPENT FMP_ADDR(0x2abfau)
#define SHOTS_PER_TURN      2

#define OTHER_PLAYERS_BITS  FMP_ADDR(0x2ae04u)   /* other_players_bits, for the image-model code */
#define PLAYER_BIT          FMP_ADDR(0x2ae0eu)   /* word per player: its own hex_flags bit, 0x10 << (p - 1) */
#define FIRST_PLAYER_BIT    0x10
#define RESERVE_HAS_TANK    FMP_ADDR(0x2b11cu)
#define RESERVE_HAS_PONTOON FMP_ADDR(0x2b11eu)
#define RESERVE_HAS_CRAB    FMP_ADDR(0x2b120u)
#define TRIM_RESERVE_KIND   3                    /* trim_reserve works for this kind only */
#define RESERVE_MAX_TANKS   12
#define RESERVE_MAX_CRABS   3
#define RESERVE_MAX_PONTOONS 6
#define TYPE_REMOVED        0xff                 /* a trimmed reserve unit's type */

#define PLAYER_UNIT_LISTS   FMP_ADDR(0x2aa90u)   /* long per player: its 73-byte hold list */
#define FLAGS_ABOARD        (FLAG_CARRIED | FLAG_STUCK)  /* 5: what the game writes for a unit going aboard */
#ifndef NEUTRAL_OWNER
#define NEUTRAL_OWNER       5                    /* a pontoon taken from the reserve belongs to no player */
#endif
#define HEX_MOUNTAIN        0x04                 /* hex_flags low byte: a mountain (range 3 for a tank) */
#define FIRE_RANGE          2                    /* a combat unit's shot range in hexes... */
#define FIRE_RANGE_FAR      3                    /* ...a super tank's, or a tank's on a mountain */

/* the shot range of `unit` standing on (col, row): FIRE_RANGE_FAR for a super tank or a tank whose hex has
 * HEX_MOUNTAIN, else FIRE_RANGE -- the rule hex_in_fire_range, in_shot_range and the fire-zone scans share */
static inline int16_t unit_fire_range(const uint8_t *unit, int16_t col, int16_t row)
{
    uint8_t type = unit[UNIT_TYPE];
    if (type == SUPER_TANK)
        return FIRE_RANGE_FAR;
    if (type == TANK && (hex_flags[board_index(col, row)] & HEX_MOUNTAIN))
        return FIRE_RANGE_FAR;
    return FIRE_RANGE;
}
/* ...for callers still on the image model: the unit's record by address */
static inline int16_t fire_range(const uint8_t *image, uint32_t unit, int16_t col, int16_t row)
{
    return unit_fire_range(image + unit, col, row);
}
#define PLAYER_VIEW_STATE   FMP_ADDR(0x2ad8cu)   /* 24-byte record per player: panel, view, selection */
#define PANEL_X             FMP_ADDR(0x2ad48u)
#define PANEL_Y             FMP_ADDR(0x2ad46u)
#define VIEW_STATE_A        FMP_ADDR(0x2ae38u)   /* the selection state words a player's view keeps */
#define VIEW_STATE_B        FMP_ADDR(0x2ae3au)
#define VIEW_STATE_C        FMP_ADDR(0x2ae3cu)
#define VIEW_STATE_D        FMP_ADDR(0x2ae3eu)
#define VIEW_STATE_E        FMP_ADDR(0x2abd2u)
#define VIEW_STATE_F        FMP_ADDR(0x2ae40u)
#define PANEL_BUTTONS_ENABLED FMP_ADDR(0x2abf8u)
#define PANEL_BUTTONS       FMP_ADDR(0x2acbau)   /* the unit panel's rect table, at the panel */
#define PANEL_BUTTONS_TEMPLATE FMP_ADDR(0x2955au) /* ...and its template at (0, 0) */
#define TIMER_RUNNING       FMP_ADDR(0x2ae22u)
#define TIMER_TICKS         FMP_ADDR(0x2ae24u)
#define TIMER_SECONDS       FMP_ADDR(0x2ae26u)
#define TIME_LIMIT          FMP_ADDR(0x2ae28u)   /* minutes per turn */
#define TIMER_MINUTES       FMP_ADDR(0x2ae2au)
#define TIMER_TENS          FMP_ADDR(0x2ae2cu)
#define TURN_COUNTDOWN      FMP_ADDR(0x2ae30u)   /* turn_countdown, for the image-model code */
#define TIMER_EVENT         FMP_ADDR(0x2ae34u)   /* nonzero once the countdown ran out (2), or a look ended the deployment (1) */
#define TIMER_EVENT_EXPIRED 2                    /* ...the countdown's value */
uint32_t ask_robot_takeover(void);                                                     /* $145F4 */
#define ROBOT_PROMPT        "ROBOT ?"            /* the original's at $14654, in TEXT */
#define ROBOT_KEY           0x24                 /* the J key's scancode: the question's own key, and its yes */
#define ROBOT_KIND          1                    /* the computer kind a player handed over becomes */
#define ROBOT_TIMER_EVENT   1                    /* timer_event's value that ends the human's turn */
#define ROBOT_KEY_UP_WAIT_PC   0x1461au          /* the release, waited for at the original's re-read of last_key ... */
#define ROBOT_KEY_DOWN_WAIT_PC 0x14622u          /* ... and the new press */
#define TIMER_C_COUNT       FMP_ADDR(0x2ab44u)   /* long: Timer C interrupts counted (timer_c_handler) */
#define TIMER_C_RATE        200                  /* Timer C runs at 200 Hz: a second of the turn clock */
#define TIMER_SECONDS_RELOAD 9                   /* the clock's digits: seconds 9..0, tens 5..0, minutes down to 0 */
#define TIMER_TENS_RELOAD   5
#define SKIP_KEY            0x1f                 /* scancode S: during the computer's turn, asks for it to skip on */
#define SKIP_REQUESTED      FMP_ADDR(0x2abf6u)   /* word: set by timer_c_handler when SKIP_KEY was down */
#define BLINK_PHASE         FMP_ADDR(0x2bac4u)   /* word: blink_turn_marker's phase (its low byte's bit 0 flips) */
extern uint8_t *blink_saved_back;                /* $2A938: the back screen pointer blink_turn_marker puts aside */
extern int16_t blink_colour;                     /* $2A93C: the colour it fills with */
#define BLINK_OFF_COLOUR    4
#define BLINK_BOX_X0        0x124                /* the turn marker's box on the screen */
#define BLINK_BOX_Y0        0x2f
#define BLINK_BOX_X1        0x138
#define BLINK_BOX_Y1        0x33
void blink_turn_marker(void);                                                           /* $25956 */
void timer_c_handler(void);                                                             /* $1955C (IRQ) */
#define TICKS_PER_MINUTE    12000                /* 200 Hz */
#define AI_TANKS            FMP_ADDR(0x2baf2u)
#define AI_CRABS            FMP_ADDR(0x2baf4u)
#define AI_LAYERS           FMP_ADDR(0x2baf6u)
#define AI_BOATS            FMP_ADDR(0x2baf8u)
#define AI_SUPER_TANKS      FMP_ADDR(0x2bafau)
#define AI_BARGES           FMP_ADDR(0x2bafcu)
#define AI_ASTRONEFS        FMP_ADDR(0x2bafeu)

int16_t count_turrets_left(int16_t player);                                            /* $13B06 */
int16_t ready_shooter(int16_t unit_no, int16_t shots);                                 /* $13F78 */
uint32_t in_fire_range(const uint8_t *shooter, int16_t col, int16_t row, int16_t target_no, int16_t target_col,
                       int16_t target_row);                                            /* $13FD2 */
uint32_t can_fire_at(int16_t target_no, int16_t shooter_no, int16_t col, int16_t row, int16_t shots);   /* $13E74 */
uint32_t unit_at_screen(int16_t x, int16_t y, int16_t *col_out, int16_t *row_out, int16_t strip_origin);   /* $13B52 */
void save_player_state(int16_t player);                                                 /* $114B8 */
void load_player_view(int16_t player);                                                  /* $11442 */
void start_turn_timer(void);                                                            /* $1136E */
#define LAST_TURN           25                   /* the game's last turn */
#define LAST_TURN_PANEL_ROWS 4                   /* begin_player_turn: a human's panel rows on the last turn */
void begin_player_turn(int16_t player);                                                 /* $10888 */
void draw_tide_banner(int16_t rising, const uint8_t *map);                              /* $1028E */
/* handle_hotkeys' keys (Atari scancodes) */
enum hotkey { KEY_SCORES = 0x13, KEY_PAUSE = 0x19, KEY_VIEW_UP = 0x22, KEY_VIEW_LEFT = 0x23, KEY_VIEW_RIGHT = 0x30,
              KEY_VIEW_DOWN = 0x31, KEY_PANEL = 0x38, KEY_OVERLAY = 0x3c, KEY_OVERVIEW = 0x40, KEY_LOOK = 0x44,
              KEY_OVERVIEW_2 = 0x6c, KEY_OVERLAY_2 = 0x6e };
#define EGG_ODDS            10                   /* the easter egg: a pause whose random16 is a multiple of 10 */
#define EGG_PAK             "best.pak"           /* the original's at $14E84, in TEXT */
#define EGG_LINE_1          "  PROGRAMMING"      /* ...$14E8D */
#define EGG_LINE_2          "BY ROLAND MORLA"    /* ...$14E9B */
#define EGG_LINE_1_Y        16
#define EGG_LINE_2_Y        24
#define PALETTE_WORDS       16
extern const uint16_t game_palette[PALETTE_WORDS];   /* $29062: the game's palette */
extern uint16_t pause_palette[PALETTE_WORDS];    /* $295F4: the paused game's (zero in the program) */
#define ARROW_KEY_WORDS     5
extern const uint16_t arrow_key_table[ARROW_KEY_WORDS];   /* $296CC: the arrow keys as joystick bits */
extern uint8_t *initial_screen_front;            /* $2A948: the screen TOS showed at start (only written) */
int32_t handle_hotkeys(void);                                                          /* $14CB8 */
#define TURRET_REBUILD_COST 2                    /* action points a turret's rebuilding costs */
void ai_rebuild_turrets(void);                                                         /* $20D60 */
void fill_player_unit_list(int16_t player);                                            /* $1885E */
uint32_t hex_in_fire_range(int16_t unit_no, int16_t col, int16_t row);                 /* $18E8E */
void ai_count_units_by_type(uint8_t *image, int16_t player);                           /* $20E06 */
void ai_take_off_cost(uint8_t *image);                                                 /* $215D4 */
uint32_t in_shot_range(uint8_t *image, uint32_t shooter, int16_t col, int16_t row, int16_t target_col,
                       int16_t target_row);                                            /* $22228 */
uint32_t unit_empty(uint8_t *image, uint32_t unit);                                    /* $20EE4 */
void hexes_within_3(uint8_t *image, int16_t col, int16_t row, uint32_t out);           /* $2219E */
#define AI_UNIT_VALUES_PTR  FMP_ADDR(0x2babcu)   /* pointer to a word per unit type: the computer kind's values */
#define ORE_VALUE           5
#define LAST_TURRET_VALUE   3000
int16_t ai_unit_value(uint8_t *image, uint32_t unit);                                  /* $22762 */
#define KIND5_ONE_TURN_IN   3                    /* ai_kind5_sink_human_unit: Random & 3 must be 0 */
#define KIND5_PLAYER_BITS   3                    /* ...a player picked as Random & 3, + 1 */
void ai_kind5_sink_human_unit(uint8_t *image);                                         /* $23A2C */
void sink_unit(uint8_t *image, int16_t unit_no);                                       /* $23B9A */
#define UNIT_TABLE_CLEARED  100                  /* init_unit_table clears this many records from unit 1 */
void init_unit_table(void);                                                            /* $18686 */
#define ZONE_OVERLAY_MAP_PTR FMP_ADDR(0x2ac22u)
#define AI_HEX_SCORES       FMP_ADDR(0x2ac76u)   /* long per player: an 888-byte map */
#define AI_COMMANDS         FMP_ADDR(0x2ac8au)   /* long per player: its command list */
#define PLAYER_UNITS_ABOARD FMP_ADDR(0x2ac9eu)   /* word per player: units already lifted off */
#define PLAYER_ORE_ABOARD   FMP_ADDR(0x2aca8u)   /* word per player: ore already lifted off */
#define LANDING_STATE       FMP_ADDR(0x2abbeu)   /* 10 bytes reset_game_state clears */
#define LANDING_STATE_BYTES 10
#define MAP_CURRENT_PTR     FMP_ADDR(0x2ab60u)
#define GAME_SETTING_A      FMP_ADDR(0x2acb2u)   /* four words reset_game_state sets: 0, 0, 1, 190 */
#define GAME_SETTING_B      FMP_ADDR(0x2acb4u)
#define GAME_SETTING_D_START 0xbe
#define ALLIANCE_MATRIX_BYTES 0x50
void reset_game_state(void);                                                            /* $1096A */
#define SHOOTER_UNITS       FMP_ADDR(0x2b27cu)   /* long per candidate: the unit record */
#define CANDIDATE_COLS      FMP_ADDR(0x2b678u)   /* word per candidate: the hex it acts from (-1: its own) */
#define CANDIDATE_ROWS      FMP_ADDR(0x2b876u)
#define OWN_HEX             0xffff
/* the unit numbers by type, as init_unit_table lays them out: tanks 1..0x20, then each type from its _FIRST */
#define CRAB_FIRST          0x21
#define SUPER_TANK_FIRST    0x29
#define LAYER_FIRST         0x2d
#define BOAT_FIRST          0x41                 /* turrets are BARGE_END..0x40 */
#define PONTOON_FIRST       0x49
#define ASTRONEF_FIRST      0x51                 /* the astronefs are units 0x51..0x54 */
#define ASTRONEF_END        0x55
#define SHOOTERS_PER_TURRET_GROUP 2              /* units of one type and slot that may fire from an astronef */
#define SHOOTER_GROUP_ROW   10                   /* the local counter array: [type][slot] words */
#define SHOOTER_GROUP_BYTES 0x32
void add_candidate(uint8_t *image, int16_t index, uint32_t unit, int16_t col, int16_t row, int with_hex);
#define CANDIDATE_ABOARD    (-1)                 /* candidate_unless_aboard: an astronef passenger */
int candidate_unless_aboard(uint8_t *image, uint32_t unit, int16_t *entries);
int turret_candidates(uint8_t *image, uint32_t unit, int16_t *entries);
int16_t ai_find_shooters(uint8_t *image, int16_t player, uint32_t out_count, int16_t with_turrets);   /* $2229C */
int16_t ai_find_carriers(int16_t player, int16_t *out_count);                          /* $24674 */
#define SCORE_IN_RANGE      2                    /* the ai_hex_scores value mark_fire_zone looks for */
void mark_fire_zone(const uint8_t *unit);                                              /* $19188 */
#define NEAR_ENTRIES        19
#define TIDE_TERRAIN_FLAGS  FMP_ADDR(0x290b2u)   /* word [tide * 5 + terrain class]: the hex_flags for it */
#define TIDE_ROW_BYTES      10
#define HEX_OCCUPIED        0x0008
#define HEX_FLAGS_LAND      1                    /* a pontoon makes a water hex this */
#define HEX_FLAGS_WATER     2                    /* tide_terrain_table: water (names.txt: "other bits water kinds") */
#define PLAYER_ACTIVE       FMP_ADDR(0x2ab80u)
#define COVERED             2                    /* hexes a player covers at least twice get its bit */
void build_fire_coverage_map(int16_t player, uint8_t *map);                            /* $18B0A */
void apply_tide_to_board(void);                                                        /* $189B2 */

#define TYPE_BARRED_HEX_FLAGS FMP_ADDR(0x290eeu) /* unit_terrain_masks, for the image-model code */
#define TIDE_SCHEDULE       FMP_ADDR(0x2abdau)   /* byte per turn: its tide */
#define TIDES               3                    /* normal, low, high */
#define ASTRONEF_FACING     1                    /* orient_astronef: unless a turret stands in direction 0 */
void update_unit_stuck_flags(int16_t player);                                           /* $10E78 */
void update_others_stuck_flags(int16_t player);                                         /* $10F32 */
void randomize_tides(void);                                                             /* $1140A */
uint32_t check_coast_hex(int16_t col, int16_t row, int16_t player);                  /* $17AEE, native */
uint32_t hex_touches_land(int16_t col, int16_t row);                                  /* $18142, native */
uint32_t hex_touches_zone(int16_t col, int16_t row, int16_t player);                  /* $181E6, native */
void clear_zone_overlay(int16_t player);                                              /* $1825E, native */
void build_zone_overlay(void);                                                        /* $182D6, native */
int16_t count_adjacent_combat_units(int16_t player, int16_t col, int16_t row, int16_t *slot_out);       /* $18F22 */
int16_t has_adjacent_mountain_tank(uint8_t *image, int16_t col, int16_t row, int16_t player);  /* $22A3C */
int16_t check_mountain_tanks(uint8_t *image, int16_t player, int16_t apply);           /* $22AFA */
void orient_astronef(uint8_t *astronef);                                               /* $1F17A */
/* ---- computer_deploy: the deployment file deploiNN.dep, records of six words (deploy_word in ai_turn.c) ---- */
extern char deploy_file_name[];                       /* $29E26: "deploi00.dep" */
#define DEPLOY_NAME_TENS    6                    /* ...its site number's two digits */
#define DEPLOY_END          (-1)                 /* a record's type word: the file's end */
#define DEPLOY_ABOARD       0x04                 /* flags: the unit goes aboard the unit at its hex */
#define DEPLOY_PLACED_MAX   36                   /* the original's frame holds this many placed unit numbers */
#define DEPLOY_ANIMATED_UNITS 4                  /* animate: the astronef and its three turrets */
#define DEPLOY_PATH_WORDS   24                   /* deploy_path_xs / _ys: 23 steps and the PATH_STEP_END */
extern const int16_t deploy_path_xs[DEPLOY_PATH_WORDS];   /* $2979E: the landing marker's path steps (animate_path) */
extern const int16_t deploy_path_ys[DEPLOY_PATH_WORDS];   /* $297CE */
#define DEPLOY_PATH_Y       0x28                 /* ...from (0, this) */
int32_t computer_deploy(int16_t player, int16_t site, int16_t animate);                /* $1F1F6 */
int16_t computer_choose_landing(void);                                                 /* $1F096 */
void computer_turn(int16_t base_points, int16_t kind);                                 /* $1ECF4 */
#define POINTS_PER_ASTRONEF 5                    /* computer_turn: action points for each astronef owned past the first */
#define ALLIANCE_BREAK_MASK 7                    /* ...an alliance with a human breaks when Random & 7 is 0 */
#define AI_KINDS            7                    /* the value tables' rows: kinds 0 (unused) .. 6 */
#define AI_KIND_UNIT_VALUE_WORDS 11              /* a unit type 0..9, then an ore item */
#define AI_KIND_TYPE_VALUE_WORDS 5
extern const int16_t ai_kind_unit_values[AI_KINDS][AI_KIND_UNIT_VALUE_WORDS];   /* $29E66: per computer kind */
extern const int16_t ai_kind_type_values[AI_KINDS][AI_KIND_TYPE_VALUE_WORDS];   /* $29F00 */
#define AI_KIND_SINKER      5                    /* the kind that may sink a human's unit each turn */
#define AI_ASTRONEF_PLAN_BYTES 32                /* ai_plan_astronef_capture's plan, in computer_turn's frame */
#define AI_RETURN_TURN      23                   /* from this turn the computer's units close in on the astronefs */
#define AI_TANKS_PER_ASTRONEF 4                  /* below this many tanks per astronef, a layer builds a tank */
#define AI_CRABS_WANTED     2                    /* ...and below this many crabs, a crab */
#define AI_HAUL_TRIES       10                   /* ai_ore_haul_step calls at most per turn */
#define BANKED_POINTS_STEP  5                    /* points carried to the next turn: a multiple of this ... */
#define BANKED_POINTS_MAX   10                   /* ... at most this */
void start_turn_points(int16_t base_points);                                           /* in $1ECF4 / $108DC */
void bank_turn_points(void);                                                           /* in $1ECF4 / $108DC */
int16_t sum_take_off_cost(uint8_t *image);                                             /* $20F1A */
int16_t astronef_take_off_cost(uint8_t *image, int16_t player);
uint32_t hex_holds(int16_t col, int16_t row, int16_t item);                             /* $1B2B6 */
#define HEX_FLAG_HOLDS      0x02                 /* hex_flags low byte: hex_holds' test (meaning not yet known) */
void play_move_sound(int16_t col, int16_t row, int16_t item);                           /* $1B354 */
#define CRAB_SLOTS          2                    /* a crab's cargo slots (load_ore_into, load_unit_into) */
int16_t load_ore_into(int16_t ore, uint8_t *transporter);                               /* $19E08 */
int16_t load_unit_into(int16_t unit_no, uint8_t *transporter);                          /* $19F04 */
#define CRAB_HEAVY_CARGO_UNIT 2                  /* place_item_at: a crab carrying unit number 2 is barred as a super tank
                                                    (the original compares the cargo's unit number, not its type) */
int16_t place_item_at(int16_t col, int16_t row, int16_t item, int16_t carrier, int16_t player);   /* $19B14 */
/* the item the selected unit is carrying in move mode (handle_crab_click takes it, end_unit_action finishes it): */
#define SELECTED_UNIT       FMP_ADDR(0x2ae50u)   /* word: the unit whose action this is */
#define CARRIED_ITEM        FMP_ADDR(0x2ae52u)   /* word: the item (unit or ore) being carried, 0 for none */
#define DISCARD_UNIT_FIRST  0x2d                 /* end_unit_action: selected units 0x2D..0x30 destroy a unit they would */
#define DISCARD_UNIT_LAST   0x30                 /* load back and keep ore instead (their role not yet traced) */
void end_unit_action(void);                                                             /* $13C18 */
void deselect_unit(int16_t mode);                                                       /* $13CE8 */
void handle_crab_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *panel_x_ref, int16_t *panel_y_ref, int16_t x, int16_t y);   /* $196EE */
void handle_layer_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *panel_x_ref, int16_t *panel_y_ref, int16_t x, int16_t y);   /* $1A304 */
void handle_barge_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *panel_x_ref, int16_t *panel_y_ref, int16_t x, int16_t y,
                        int16_t locked); /* $1A848 */
#define HOLD_SLOT_BUTTONS   4                    /* handle_astronef_click: panel buttons 0-3 are hold list entries */
#define HOLD_LIST_LAST      0x48                 /* ...the list's last entry, as far as the scroll goes */
void handle_astronef_click(int16_t *unit_ref, int16_t *carried_ref, int16_t *scroll_ref, int16_t *panel_x_ref, int16_t *panel_y_ref,
                           int16_t x, int16_t y, int16_t locked); /* $1AB62 */
void apply_tide(int16_t rising);                                                       /* $10250 */
#define NEAR_RING_HEXES     FMP_ADDR(0x2a94cu)   /* the hexes around the selected unit (unit_neighbour_hexes, all) */
#define TURRET_RING_HEXES   FMP_ADDR(0x2a99cu)   /* ...with only intact turrets */
#define ACTIVE_BUTTONS_PTR  FMP_ADDR(0x2a9ecu)   /* pointer to the shown panel's button table */
#define CARRY_TABLE_ROW     11
#define CARRY_TABLE_TYPES   10                   /* carry_table: a row per carrier type 0..9 */
extern const uint8_t carry_table[CARRY_TABLE_TYPES][CARRY_TABLE_ROW];   /* $292DA */
#define SHOT_ACTION_POINTS  2                    /* a shot's cost; a step before it costs one more */
#define AI_GRAPH_LIST_ENDS  FMP_ADDR(0x2b13eu)   /* 3 pointers: each class's move-graph list ends */
#define AI_GRAPH_NEIGHBOURS FMP_ADDR(0x2b264u)   /* 3 pointers: ...and neighbour slots */
void ai_build_move_graphs(uint8_t *image);                                             /* $2162E */
#define SHOOTER_COUNT       FMP_ADDR(0x2baeeu)   /* word: the planners' ai_find_shooters candidate count */
#define SHOOTER_TOTAL       FMP_ADDR(0x2baecu)   /* word: ...and the shooters it found */
/* an AI plan, as the ai_plan_* planners fill it */
#define PLAN_SCORE          0                    /* word: its cost (astronef capture) or its score (capture) */
#define PLAN_SCORE_WORD     (PLAN_SCORE / 2)     /* ...as an index into capture_plan / shot_plan */
#define PLAN_TARGET         2                    /* word: the unit it is against */
#define PLAN_BONUS          4                    /* word: capture's mountain bonus (each costs a point) */
#define PLAN_UNIT           6                    /* long: the record of the unit that carries it out */
#define PLAN_UNIT2          0xa                  /* long: capture's second unit */
#define PLAN_HEX            0xe                  /* col, row words: where the (first) unit goes */
#define PLAN_HEX2           0x12                 /* col, row words: where the second goes */
#define PLAN_FROM_COL       0x16                 /* words: the hex the (first) unit sets out from */
#define PLAN_FROM_ROW       0x18
#define PLAN_FROM2_COL      0x1a                 /* words: ...and the second */
#define PLAN_FROM2_ROW      0x1c
#define TURRET_HEXES_BYTES  80                   /* ai_plan_astronef_capture's frame list: hexes by the turrets */
#define CAPTURE_HEXES_BYTES 96                   /* ai_plan_capture's frame list: the target's neighbours */
#define AI_TYPE_VALUES_PTR  FMP_ADDR(0x2bac0u)   /* pointer: a word per unit type, its worth to the AI */
#define CAPTURE_BEST_SCORE  FMP_ADDR(0x2bab0u)   /* word: the best capture score so far (the caller starts it low) */
int16_t ai_plan_astronef_capture(uint8_t *image, uint32_t plan);                       /* $2374E */
int16_t ai_plan_capture(uint8_t *image, uint32_t target, uint32_t plan);               /* $22CDE */
#define FIRE_ZONE_FLAGS_PTR FMP_ADDR(0x2ad52u)   /* hex_flags_scratch (world_state.h), for the image-model code */
#define AI_GRAPH_LIST_ENDS_2 FMP_ADDR(0x2b14au)  /* 3 pointers: a second set of move graphs, built on that copy ... */
#define AI_GRAPH_NEIGHBOURS_2 FMP_ADDR(0x2b270u) /* ... and its neighbour slots */
#define SHOT_BEST_SCORE     FMP_ADDR(0x2bab2u)   /* word: the best shot score so far (the caller starts it low) */
#define SHOT_HEXES_BYTES    180                  /* ai_plan_shot_at's frame list: the hexes within 3 of the target */
#define SHOT_SCORE_OFFSET   5                    /* a shot scores 5 below a capture of the same units and moves */
int16_t ai_plan_shot_at(uint8_t *image, uint32_t target, uint32_t plan);               /* $2176C */
/* the plan executors (src/ai_tactics.c): a unit routed and moved, then the planned action */
void ai_move_unit_to(uint8_t *image, uint32_t unit, int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row);  /* $235C8 */
void ai_move_avoiding_fire(uint8_t *image, uint32_t unit, uint32_t enemy, int16_t from_col, int16_t from_row, int16_t to_col,
                           int16_t to_row);                                           /* $22566 */
void ai_exec_board_astronef(uint8_t *image, uint32_t plan);                            /* $21454 */
void ai_exec_fire(uint8_t *image, uint32_t plan);                                      /* $224B6 */
void ai_exec_capture(uint8_t *image, uint32_t plan);                                   /* $23550 */
void ai_exec_astronef_capture(uint8_t *image, uint32_t plan);                          /* $239C8 */
int16_t ai_step_aside(uint8_t *image, uint32_t unit);                                  /* $228CC */
void ai_split_mountain_tanks(uint8_t *image);                                          /* $22818 */
int16_t ai_astronefs_load_ore(uint8_t *image);                                         /* $214F6 */
void ai_free_stranded(uint8_t *image);                                                 /* $20ACC */
int16_t ai_choose_astronef_move(uint8_t *image, uint32_t plan, uint32_t hexes, uint32_t astronefs, int16_t mode);  /* $210A4 */
void ai_return_to_astronefs(uint8_t *image, int16_t mode);                             /* $20FAC */
void ai_layer_fetch_and_build(uint8_t *image, int16_t build_type);                     /* $207B6 */
uint32_t ai_plan_ore_haul(uint8_t *image, uint32_t list);                              /* $23CB0 */
void ai_ore_haul_step(uint8_t *image);                                                 /* $2416E */
#define AI_HAUL_STOP        FMP_ADDR(0x2bb00u)   /* word: set when no ore haul can go on this turn (its caller stops trying) */
#define PLAN_SCORE_LOW      0x8300               /* the best-score start ai_try_attack and ai_try_capture set */
#define SHOT_PLAN           FMP_ADDR(0x2ba92u)   /* ai_try_attack's plan */
#define CAPTURE_PLAN        FMP_ADDR(0x2ba74u)   /* ai_try_capture's plan */
int16_t ai_try_attack(uint8_t *image);                                                 /* $21696 */
int16_t ai_try_capture(uint8_t *image);                                                /* $22BAC */
int16_t count_combat_units_next_to_pair(int16_t player, int16_t col, int16_t row, int16_t col2, int16_t row2,
                                        int16_t *slot_out);                            /* $18FEC */
int16_t check_fire_single(int16_t target_no, int16_t unused, int16_t shooter_no, int16_t x, int16_t y, int16_t target_col,
                          int16_t target_row, int16_t *moved_out);                     /* $14080 */
int16_t check_fire_pair(int16_t target_no, int16_t target2_no, int16_t unused, int16_t shooter_no, int16_t x, int16_t y,
                        int16_t target_col, int16_t target_row, int16_t target2_col, int16_t target2_row,
                        int16_t *moved_out);                                           /* $14254 */
int16_t take_from_hex(int16_t col, int16_t row, int16_t mover_no, int16_t player);      /* $1995E */
#define PLAYER_HOLD_COUNTS  FMP_ADDR(0x2aaa4u)   /* word per slot: the units in its hold list */
#define ASTRONEF_VIEW_ENTRIES 10                 /* the astronef panel's nine buttons and the RECT_NONE entry */
extern const int16_t astronef_view_layout[ASTRONEF_VIEW_ENTRIES][RECT_ENTRY_WORDS];   /* $29276: at (0, 0) */
extern int16_t astronef_view_buttons[ASTRONEF_VIEW_ENTRIES][RECT_ENTRY_WORDS];        /* $2AAAE: at the panel */
#define ASTRONEF_VIEW_LAYOUT FMP_ADDR(0x29276u)  /* ...the same tables, for the image-model code */
#define ASTRONEF_VIEW_BUTTONS FMP_ADDR(0x2aaaeu)
#define COMMON_VIEW_ENTRIES 5                    /* the common info view's four buttons and the RECT_NONE entry */
#define TRANSPORTER_VIEW_ENTRIES 8               /* the barge's and the layer's six and RECT_NONE, padded up to the next */
extern const int16_t common_view_layout[COMMON_VIEW_ENTRIES][RECT_ENTRY_WORDS];          /* $291A4 */
extern const int16_t layer_view_layout[TRANSPORTER_VIEW_ENTRIES][RECT_ENTRY_WORDS];      /* $291D6 */
extern const int16_t barge_view_layout[TRANSPORTER_VIEW_ENTRIES][RECT_ENTRY_WORDS];      /* $29226 */
extern int16_t barge_view_buttons[TRANSPORTER_VIEW_ENTRIES][RECT_ENTRY_WORDS];           /* $2A9F0 */
extern int16_t layer_view_buttons[TRANSPORTER_VIEW_ENTRIES][RECT_ENTRY_WORDS];           /* $2AA40 */
extern int16_t common_view_buttons[COMMON_VIEW_ENTRIES][RECT_ENTRY_WORDS];               /* $2AB12 */
int16_t *show_unit_info(int16_t dx, int16_t dy, const uint8_t *unit);                   /* $10058 */
int16_t *begin_unit_list_view(int16_t dx, int16_t dy, const uint8_t *unit, int16_t *rect_dst, const int16_t *rect_src);/* $10006 */
int16_t find_capturable_astronef(int16_t col, int16_t row);                            /* $13A70 */
void change_unit_owner(uint8_t *unit, int16_t player, int16_t slot);                    /* $1A7A2 */
int16_t hexes_in_range(int16_t col, int16_t row, int16_t skip_col, int16_t skip_row, int16_t skip2_col, int16_t skip2_row,
                       int16_t player);                                                /* $18CE2 */
#define RING_COL_DELTAS     FMP_ADDR(0x29378u)   /* 37 signed bytes: the hexes within 3, column deltas */
#define RING_ROW_DELTAS_ODD FMP_ADDR(0x293b0u)   /* ...row deltas from an odd column */
#define RING_ROW_DELTAS_EVEN FMP_ADDR(0x293d5u)  /* ...from an even column */
#define RING_ENTRIES        37
extern const int8_t ring_facings[RING_ENTRIES];  /* $28EFC: per ring entry, the facing it lies in */
/* the rings as native data (board_setup.c, pinned; the original's seven tables in a row from $29353): each entry's
 * distance from the centre, then the column deltas and the row deltas from an odd and an even column */
extern const int8_t ring_distances[RING_ENTRIES];                                      /* $29353 */
extern const int8_t ring_col_deltas[RING_ENTRIES];                                     /* $29378 */
extern const int8_t near_col_deltas[NEAR_ENTRIES];                                     /* $2939D */
extern const int8_t ring_row_deltas_odd[RING_ENTRIES];                                 /* $293B0 */
extern const int8_t ring_row_deltas_even[RING_ENTRIES];                                /* $293D5 */
extern const int8_t near_row_deltas_odd[NEAR_ENTRIES];                                 /* $293FA */
extern const int8_t near_row_deltas_even[NEAR_ENTRIES];                                /* $2940D */
#define NO_FACING           6
#define SHUTTER_SLOTS_X0    0x78                 /* draw_computer_player_slots: the slots' band ... */
#define SHUTTER_SLOTS_Y0    0x56
#define SHUTTER_SLOTS_X1    0xc8
#define SHUTTER_SLOTS_Y1    0x72
#define SHUTTER_SLOTS_COLOUR 6                   /* ...its colour, and each player's slot within it */
#define SHUTTER_SLOT_X      0x80
#define SHUTTER_SLOT_PIXELS 16
void draw_computer_player_slots(void);                                                  /* $1CC22 */
void remove_item_at(const uint8_t *unit);                                               /* $17E00 */
void destroy_item_at(int16_t col, int16_t row, int16_t item);                           /* $1A5D4 */
#define ASTRONEF_CHOSEN     FMP_ADDR(0x2ae18u)   /* astronef_chosen, for the image-model code */
#define SLOT_MARK_FORMAT    "OK"                 /* the original's at $1D00E, in TEXT */
#define SLOT_MARK_Y         0x68
#define SLOT_MARK_INK       2
#define SLOT_MARK_PAPER     0
#define SHUTTER_FRAME       4                    /* the shutter's frame sprite (PANEL_FRAME_SPRITES), by its bottom */
void draw_owned_astronef_slots(void);                                                   /* $1CF1C */
#define SHUTTER_LEFT_X      120                  /* the shutter halves' bottom-left x when closed, and their y */
#define SHUTTER_RIGHT_X     152
#define SHUTTER_Y           114
void animate_shutter_players(int16_t offset);                                           /* $1CBB6 */
void animate_shutter_astronefs(int16_t offset);                                         /* $1D1CE */
#define SHUTTER_OPEN        32                   /* the shutter's last frame: each half that many pixels out */
#define SHUTTER_SFX         6                    /* sfx_loop's entry while it opens */
void tide_forecast_screen(void);                                                        /* $1C538 */
/* ---- propose_alliance ---- */
#define SHUTTER_CURSOR_SHAPE 1                   /* the cursor shape while the shutter is up */
extern const int16_t player_slot_rects[MAX_PLAYERS + 1][RECT_ENTRY_WORDS];   /* $29C28: the four slots under the shutter, ended */
#define SLOT_KEY_FIRST      0x3b                 /* F1..F4 pick the shutter's slots 1..4 (an alliance, an astronef) */
#define ALLIANCE_ODDS_MASK  0x1f                 /* xbios_random's low bits all clear (1 in 32): the computer's side set */
#define ALLIANCE_OK         "OK"                 /* the original's at $1CF18, in TEXT, over the accepting player's slot */
#define ALLIANCE_OK_INK     2
#define ALLIANCE_OK_Y       0x68
#define ALLIANCE_OK_VBLS    200                  /* ...shown until a press or this many VBLs */
void propose_alliance(void);                                                            /* $1CCAE */
int16_t choose_owned_astronef(void);                                                    /* $1D012 */
/* ---- astronef_dialog: the take-off question's two answers (take off, stay) under the shutter ---- */
#define TAKE_OFF_RECT_ENTRIES 3                  /* take_off_rects: answer 0 (take off), answer 1 (stay), ended */
extern const int16_t take_off_rects[TAKE_OFF_RECT_ENTRIES][RECT_ENTRY_WORDS];   /* $29C0A */
#define TAKE_OFF_SPRITE     2                    /* the question, in SHUTTER_SPRITES */
#define TAKE_OFF_BOX_X      0x7e                 /* the current answer's box: answer 0's left */
#define TAKE_OFF_BOX_STRIDE 0x21                 /* ...each answer's this much further right */
#define TAKE_OFF_BOX_W      0x20                 /* ...its width, rows and colour */
#define TAKE_OFF_BOX_Y0     0x5a
#define TAKE_OFF_BOX_Y1     0x6a
#define TAKE_OFF_BOX_COLOUR 0xb
int16_t astronef_dialog(void);                                                          /* $1C8A6 */
int16_t ask_take_off(int16_t player);                                                   /* $1116E */
#define TAKE_OFF_PATH_WORDS 27                   /* take_off_path_xs / _ys: 26 steps and the PATH_STEP_END */
extern const int16_t take_off_path_xs[TAKE_OFF_PATH_WORDS], take_off_path_ys[TAKE_OFF_PATH_WORDS];   /* $297FE, $29834 */
void astronef_take_off(uint8_t *astronef);                                              /* $13D04 */
void computer_take_off(void);                                                           /* $21498 */
/* ---- human_choose_landing ---- */
#define LANDING_HOT_SPOT    15                   /* the mouse to the hull's middle: the hex the astronef lands on */
#define LANDING_TURN_VSYNCS 6                    /* the low loop held while the astronef turns */
#define LANDING_TURRET_SPAN 5                    /* the turrets' directions: the orientation, +2 and +4 */
#define LANDING_COL_FIRST   1                    /* a turret's hex stays off the board's outer columns ... */
#define LANDING_COL_LAST    (BOARD_COLS - 2)
#define LANDING_ROW_FIRST   1                    /* ... and its outer rows (an odd column's one row lower) */
#define LANDING_ROW_LAST    (BOARD_ROWS - 3)
int16_t human_choose_landing(int16_t astronef_no, const int16_t *turrets);             /* $16ACE */
/* ---- human_deploy ---- */
#define DEPLOY_KEY_FREE_MODE 0x1d                /* Ctrl: toggles setting units down anywhere can_drop_at allows */
#define DEPLOY_KEY_SCROLL_DOWN 0x10              /* Q / W: the hold list's scroll buttons; Esc: the look button */
#define DEPLOY_KEY_SCROLL_UP 0x11
#define DEPLOY_KEY_LOOK     0x01
#define DEPLOY_ICON_OFFSET  15                   /* the carried unit's icon this far up and left of the mouse */
void human_deploy(int16_t player, int16_t zone);                                       /* $17246 */
#define DEPLOY_BY_HAND      LANDING_STATE        /* word per player: 1 deploys a computer player by hand (turn_deployment) */
void turn_deployment(void);                                                            /* $10480 */
void turn_landing(void);                                                               /* $102F0 */
int16_t turn21_take_off_decision(void);                                                /* $10FB6 */
void game_main(void);                                                                  /* $10A6E */
void start_game(void);                                                                 /* $101BE */
void fmp_main(void);                                                                   /* $1013A main (a name C reserves) */
#define GAME_DISK_PROMPT    "INSERT FULL METAL PLANETE DISK"   /* the original's at $1D2B0, in TEXT */
void prompt_insert_disk(const char *text, int16_t prompt_while);                        /* $1D2D0 */
void prompt_game_disk(void);                                                            /* $1D29E */
#define SAVE_DISK_PROMPT    "INSERT SAVE GAME DISK"   /* the original's at $1D288, in TEXT */
void prompt_save_disk(void);                                                            /* $1D274 */
void save_game_dialog(void);                                                           /* $1D328 */
#define FORECAST_FORMAT     "%I%C21+2+3+4"       /* the original's at $1C898, in TEXT */
#define FORECAST_X          0x85                 /* draw_tide_forecast: the turns' labels, then a 16-px cell each */
#define FORECAST_LABEL_Y    0x59
#define FORECAST_TOP        0x63                 /* a cell: sky to the tide's line, water below */
#define FORECAST_LOW_LINE   0x69
#define FORECAST_HIGH_LINE  0x6d
#define FORECAST_BOTTOM     0x6e
#define FORECAST_CELL       8
#define FORECAST_TURNS      4
#define FORECAST_LAST_TURN  25
#define FORECAST_BAND_COLOUR 0
#define FORECAST_SKY        1
#define FORECAST_WATER      7
#define FORECAST_NONE       12
#define TIDE_LOW_VALUE      0                    /* tide_schedule's values: the line is low, high, or the cell is water */
#define TIDE_HIGH_VALUE     1
#define TIDE_FLOOD_VALUE    2
void draw_tide_forecast(int16_t turns, int16_t from);                                   /* $1C746 */
#define PLAYER_KIND         FMP_ADDR(0x2ab8cu)   /* word per player: 0 human, 1-6 a computer kind */
#define PLAYER_KINDS        7
extern const uint8_t kind_alliances[PLAYER_KINDS][PLAYER_KINDS];   /* $28E7C: kind pairs that start allied */
#define ALLIANCE_MATRIX     FMP_ADDR(0x2ac26u)   /* word [p * 16 + q * 2]: p and q allied */
#define ALLIANCE_ROW_BYTES  16
#define ALLIANCE_ROW        16

int16_t ring_direction(int16_t from_col, int16_t from_row, int16_t to_col, int16_t to_row);   /* $13BA2 */
/* fire_at_target's shot state (world_state.h), and the same words for the image-model code: */
#define FIRE_ACTIVE         FMP_ADDR(0x2ae54u)
#define FIRE_STEP           FMP_ADDR(0x2ae56u)
#define FIRE_COL            FMP_ADDR(0x2ae58u)
#define FIRE_ROW            FMP_ADDR(0x2ae5au)
#define FIRE_TIMER          FMP_ADDR(0x2aef2u)
#define FIRE_VICTIM         FMP_ADDR(0x2ae5cu)
#define FIRE_VICTIM_ROW     FMP_ADDR(0x2ae5eu)
#define FIRE_VICTIM_COL     FMP_ADDR(0x2ae60u)
#define FIRE_STEP_START     (-6)
#define FIRE_TIMER_START    12
#define FIRE_COST           2                    /* action points */
void fire_at_target(int16_t target, int16_t shooter, int16_t shooter2, int16_t col, int16_t row);   /* $1448E */
void init_alliances(void);                                                              /* $11518 */
void init_player_bits(void);                                                            /* $10F6E */
void count_reserve_units(void);                                                      /* $1599C */
void trim_reserve(int16_t kind);                                                       /* $18920 */
void give_units(int16_t count, int16_t type, int16_t player);                          /* $1881A */
void count_players(void);                                                              /* $1E0C2 */
int16_t count_weather_layers(int16_t player);                                           /* $1C700 */
void record_astronef_owners(void);                                                      /* $1159E */
void capture_astronef(uint8_t *astronef, int16_t new_owner, int16_t loser);           /* $13810 */
void reset_shots(void);                                                                 /* $113A6 */

#endif
