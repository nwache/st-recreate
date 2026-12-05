/* The sprite and map resources (src/sprites.c): toutspr.pak's banks and maree.pak's tide maps. */
#ifndef FMP_SPRITES_H
#define FMP_SPRITES_H

#include <stdint.h>

#include "fmp.h"

#define TOUTSPR_NAME        FMP_ADDR(0x23c7au)   /* "toutspr", in TEXT */
#define MAREE_NAME          FMP_ADDR(0x23c82u)   /* "maree", in TEXT */
#define TOUTSPR_BLOCK       FMP_ADDR(0x2bac6u)   /* pointer: toutspr.pak's block, to Mfree */
#define MAREE_BLOCK         FMP_ADDR(0x2bacau)   /* pointer: maree.pak's block */
/* toutspr.pak's entries go to these sprite bank pointers, in order (those not yet named by their address) */
#define SPRITE_BANK_2AF04   FMP_ADDR(0x2af04u)
#define SPRITE_BANK_2B110   FMP_ADDR(0x2b110u)
#define FLASH_SPRITES       FMP_ADDR(0x2aeeeu)   /* animate_shot's flash frames */
#define SHUTTER_SPRITES     FMP_ADDR(0x2b1b4u)
#define SPRITE_BANK_2B1B8   FMP_ADDR(0x2b1b8u)
#define SPRITE_BANK_2AEEA   FMP_ADDR(0x2aeeau)
#define SPRITE_BANK_2B1BC   FMP_ADDR(0x2b1bcu)
#define TOUTSPR_ENTRIES     12
#define MAREE_ENTRIES       4
#define MAP_LOW_PTR         FMP_ADDR(0x2ab64u)   /* pointer: the low-tide terrain map (cargo.h has the normal one) */
#define MAP_HIGH_PTR        FMP_ADDR(0x2ab68u)   /* ...and the high-tide one */
#define RESOURCE_ENTRIES_BYTES 80                /* load_sprites' frame array for a container's entry pointers */

#define CADRE_NAME          FMP_ADDR(0x23caau)   /* "cadre", in TEXT */
#define CADRE_BLOCK         FMP_ADDR(0x2bb02u)   /* pointer: cadre.pak's block */
void load_sprites(uint8_t *image);                                                     /* $23BEA */
void load_cadre(uint8_t *image);                                                       /* $23C88 */

#endif
