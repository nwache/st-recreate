/* The sprite and map resources (src/sprites.c): toutspr.pak's banks and maree.pak's tide maps. */
#ifndef FMP_SPRITES_H
#define FMP_SPRITES_H

#include <stdint.h>

#include "fmp.h"

/* the image model's names for toutspr.pak's sprite bank pointers (the native ones below) */
#define SPRITE_BANK_2AF04   FMP_ADDR(0x2af04u)
#define SPRITE_BANK_2B110   FMP_ADDR(0x2b110u)
#define FLASH_SPRITES       FMP_ADDR(0x2aeeeu)   /* animate_shot's flash frames */
#define SHUTTER_SPRITES     FMP_ADDR(0x2b1b4u)
#define SPRITE_BANK_2AEEA   FMP_ADDR(0x2aeeau)
#define MAP_LOW_PTR         FMP_ADDR(0x2ab64u)   /* pointer: the low-tide terrain map (cargo.h has the normal one) */
#define MAP_HIGH_PTR        FMP_ADDR(0x2ab68u)   /* ...and the high-tide one */
#define RESOURCE_ENTRIES     20                   /* load_sprites' frame array: a container's entry pointers */

/* the resources as native data (src/sprites.c), each pinned at the original's address (include/fmp_at.h) */
extern uint8_t *toutspr_block;                   /* $2BAC6: toutspr.pak's block, to Mfree */
extern uint8_t *maree_block;                     /* $2BACA: maree.pak's block */
extern uint8_t *cadre_pak;                       /* $2BB02: cadre.pak's block */
extern uint8_t *cadre_data;                      /* $2B126: its first entry, the message bar's pieces */
extern uint8_t *terrain_tiles;                   /* $2AF04: a 32x32 tile per terrain value */
extern uint8_t *unit_sprites;                    /* $2B10C: the units */
extern uint8_t *icon_sprites;                    /* $2B110: the panels' icons (ore, a loaded barge, facings) */
extern uint8_t *panel_frame_sprites;             /* $2B118: the panel frame */
extern uint8_t *ore_sprites;                     /* $2B108: the ore items */
extern uint8_t *shot_sprites;                    /* $2B114: the shot icon */
extern uint8_t *digit_sprites;                   /* $2B122: the digits 0..9 */
extern uint8_t *flash_sprites;                   /* $2AEEE: animate_shot's flash frames */
extern uint8_t *shutter_sprites;                 /* $2B1B4: the shutter */
extern uint8_t *score_astronef_sprites;          /* $2B1B8: the scores' astronefs */
extern uint8_t *fire_mark_sprites;               /* $2AEEA: the target mark's three frames */
extern uint8_t *frame_piece_sprites;             /* $2B1BC: the overview frame's pieces */
extern uint8_t *map_low;                         /* $2AB64: a byte per hex, the terrain at low tide */
extern uint8_t *map_high;                        /* $2AB68: ...and at high tide */

void load_sprites(void);                                                               /* $23BEA */
void load_cadre(void);                                                                 /* $23C88 */

#endif
