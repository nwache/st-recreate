/* Cargo and landing helpers (src/actions.c, src/ai_turn.c, src/ai_plan.c). */
#ifndef FMP_CARGO_H
#define FMP_CARGO_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"

#define PLAYER_LANDING_SITE FMP_ADDR(0x2abc8u)   /* word per player 1..4: the site each landed on */
#define HEX_LIST_END_COL    0                    /* a hex list ends at a negative column */
#define CRAB_SLOTS          2
#define LAYER_SLOTS         1

#define BARGE_FIRST         0x31                 /* the barges are units 0x31..0x34 */
#define BARGE_END           0x35
#define FACINGS             6
#define LANDING_HULL        3                    /* draw_landing_marker: the hull and turret sprites (SHOT_SPRITES) */
#define LANDING_TURRET      0
#define LANDING_SWATCH_LO   15                   /* the owner's colour at the hull's centre, both axes */
#define LANDING_SWATCH_HI   17
#define LANDING_NEAR        16                   /* a turret's offsets from the hull */
#define LANDING_FAR         32
#define LANDING_ROW         24
void draw_landing_marker(int16_t x, int16_t y, int16_t orientation, int16_t unit_no);   /* $16F10 */
#define LANDING_ZONE_MAP_PTR FMP_ADDR(0x2b19cu)  /* pointer to a byte per hex: the player whose zone it is */
#define HEX_OFF_BOARD       0x4000               /* hex_flags bit of the half hexes at odd columns' ends */

int16_t barge_slots_for(const uint8_t *unit);                                           /* $1A14E */
void rotate_barge(int16_t unit_no);                                                     /* $1B238 */
#define TURRETS_LEFT        FMP_ADDR(0x2ab76u)   /* word per owner slot: the astronef's intact turrets */
#define FLAGS_WRECK         (FLAG_DESTROYED | FLAG_STUCK)   /* 0x11: a destroyed turret, left on its hex */
#define FLAGS_GONE          FLAG_STUCK                      /* 1: a destroyed unit */
#define FACING_GONE         6
void destroy_unit(int16_t unit_no);                                                     /* $1A70E */
#ifndef NEUTRAL_OWNER
#define NEUTRAL_OWNER       5                    /* a pontoon taken from the reserve belongs to no player */
#endif
extern int16_t saved_col, saved_row;             /* $2BB06, $2BB08: move_unit_temp's saved position (sign-extended) */
extern int16_t saved_col2, saved_row2;           /* $2BB0A, $2BB0C: ...a barge's second hex */
#define CANDIDATES          255                  /* the candidate lists' words, up to capture_plan at $2BA74 */
extern uint8_t *shooter_units[CANDIDATES];      /* $2B27C: per candidate, the unit record (ai_tactics.c) */
extern int16_t shooter_cols[CANDIDATES];         /* $2B678: per candidate, the hex it acts from (-1: its own) */
extern int16_t shooter_rows[CANDIDATES];         /* $2B876 */
void move_unit_temp(uint8_t *unit, int16_t index);                                     /* $247EE */
void restore_unit_pos(uint8_t *unit);                                                   /* $24876 */
int16_t take_unit_from_reserve(int16_t type, const uint8_t *builder);                   /* $1A566 */
void clear_ore_in_zone(int16_t player);                                                /* $171C2 */
#define MAP_NORMAL_PTR      FMP_ADDR(0x2ab5cu)   /* pointer to the normal-tide terrain map, a byte per hex */
#define TERRAIN_LAND        0
#define TERRAIN_SEA         1
#define TERRAIN_MOUNTAIN    3                    /* terrain classes as names.txt reads the 0x28fde table */
#define TERRAIN_REEF        4
#define ORE_SPACING         3                    /* ore on every third hex of every third column */
#define ORE_ODD_FIRST_ROW   2                    /* odd columns start two rows down */
void place_initial_ore(void);                                                          /* $17138 */
void init_hex_flags(void);                                                             /* $18AB8 */
int16_t cargo_slot_of(const uint8_t *unit, int16_t item);                               /* $1AF66 */
uint32_t hex_in_list(int16_t col, int16_t row, const int16_t *list);                    /* $1B27C */
uint32_t landing_site_taken(int16_t site);                                             /* $1F104 */
#define LANDING_SITES       15
extern const uint16_t site_conflicts[LANDING_SITES];   /* $29780: per site, the sites too close to land beside it */
uint32_t nearby_site_taken(int16_t site);                                              /* $1F136 */
uint32_t transporter_full(const uint8_t *unit);                                         /* $248A6 */

#endif
