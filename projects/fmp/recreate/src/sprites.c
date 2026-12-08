/* The sprite and map resources, verified against the original on the target (make test; gen_batch17.py). Native
 * (batch 130): the banks' pointers are defined here, pinned; load_pak_resource is still on the image model. */
#include "fmp_at.h"
#include "screen.h"
#include "sprites.h"
#include "world_state.h"

FMP_AT(0x2bac6) uint8_t *toutspr_block;
FMP_AT(0x2baca) uint8_t *maree_block;
FMP_AT(0x2bb02) uint8_t *cadre_pak;
FMP_AT(0x2b126) uint8_t *cadre_data;
FMP_AT(0x2af04) uint8_t *terrain_tiles;
FMP_AT(0x2b10c) uint8_t *unit_sprites;
FMP_AT(0x2b110) uint8_t *icon_sprites;
FMP_AT(0x2b118) uint8_t *panel_frame_sprites;
FMP_AT(0x2b108) uint8_t *ore_sprites;
FMP_AT(0x2b114) uint8_t *shot_sprites;
FMP_AT(0x2b122) uint8_t *digit_sprites;
FMP_AT(0x2aeee) uint8_t *flash_sprites;
FMP_AT(0x2b1b4) uint8_t *shutter_sprites;
FMP_AT(0x2b1b8) uint8_t *score_astronef_sprites;
FMP_AT(0x2aeea) uint8_t *fire_mark_sprites;
FMP_AT(0x2b1bc) uint8_t *frame_piece_sprites;
FMP_AT(0x2ab64) uint8_t *map_low;
FMP_AT(0x2ab68) uint8_t *map_high;

/* name + ".PAK" loaded (load_pak_resource), each container entry's pointer into entries */
static uint8_t *load_resource(const char *name, uint8_t **entries)
{
    return (uint8_t *)(uintptr_t)load_pak_resource(LEGACY_IMAGE, LEGACY_ADDRESS(name), LEGACY_ADDRESS(entries));
}

/* $23BEA: toutspr.pak, each entry's pointer into its sprite bank pointer; then maree.pak, its four maps into
 * the normal, low and high tide maps and the landing zone map */
void load_sprites(void)
{
    static uint8_t **const banks[] = {
        &terrain_tiles, &unit_sprites, &icon_sprites, &panel_frame_sprites, &ore_sprites, &shot_sprites, &digit_sprites,
        &flash_sprites, &shutter_sprites, &score_astronef_sprites, &fire_mark_sprites, &frame_piece_sprites,
    };
    static uint8_t **const maps[] = {&map_normal, &map_low, &map_high, &landing_zone_map};
    uint8_t *entries[RESOURCE_ENTRIES];
    toutspr_block = load_resource("toutspr", entries);
    for (unsigned i = 0; i < sizeof banks / sizeof banks[0]; i++)
        *banks[i] = entries[i];
    maree_block = load_resource("maree", entries);
    for (unsigned i = 0; i < sizeof maps / sizeof maps[0]; i++)
        *maps[i] = entries[i];
}

/* $23C88: cadre.pak, its first entry the message bar's pieces */
void load_cadre(void)
{
    uint8_t *entries[RESOURCE_ENTRIES];
    cadre_pak = load_resource("cadre", entries);
    cadre_data = entries[0];
}
