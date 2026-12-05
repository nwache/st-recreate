/* The sprite and map resources, verified against the original by test/test_catalog.py (gen_batch17.py). */
#include "machine.h"
#include "frame.h"
#include "cargo.h"
#include "panels.h"
#include "players.h"
#include "screen.h"
#include "sprites.h"

/* $23BEA: toutspr.pak, each entry's pointer into its sprite bank pointer; then maree.pak, its four maps into
 * the normal, low and high tide maps and the landing zone map */
void load_sprites(uint8_t *image)
{
    FRAME_ARRAY(entries, RESOURCE_ENTRIES_BYTES);
    const uint32_t banks[TOUTSPR_ENTRIES] = {
        SPRITE_BANK_2AF04, UNIT_SPRITES, SPRITE_BANK_2B110, PANEL_FRAME_SPRITES, ORE_SPRITES, SHOT_SPRITES, DIGIT_SPRITES,
        FLASH_SPRITES, SHUTTER_SPRITES, SPRITE_BANK_2B1B8, SPRITE_BANK_2AEEA, SPRITE_BANK_2B1BC,
    };
    const uint32_t maps[MAREE_ENTRIES] = {MAP_NORMAL_PTR, MAP_LOW_PTR, MAP_HIGH_PTR, LANDING_ZONE_MAP_PTR};
    wr32(image + TOUTSPR_BLOCK, load_pak_resource(image, TOUTSPR_NAME, entries));
    for (uint32_t i = 0; i < TOUTSPR_ENTRIES; i++)
        wr32(image + banks[i], be32(image + entries + 4 * i));
    wr32(image + MAREE_BLOCK, load_pak_resource(image, MAREE_NAME, entries));
    for (uint32_t i = 0; i < MAREE_ENTRIES; i++)
        wr32(image + maps[i], be32(image + entries + 4 * i));
}

/* $23C88: cadre.pak, its first entry the message bar's pieces (CADRE_SPRITES) */
void load_cadre(uint8_t *image)
{
    FRAME_ARRAY(entries, RESOURCE_ENTRIES_BYTES);
    wr32(image + CADRE_BLOCK, load_pak_resource(image, CADRE_NAME, entries));
    wr32(image + CADRE_SPRITES, be32(image + entries));
}
