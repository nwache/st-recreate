/* ai_plan module helpers, verified against the original by test/test_catalog.py (gen_cargo.py). */
#include "machine.h"
#include "cargo.h"
#include "players.h"
#include "units.h"

static uint32_t slots_full(const uint8_t *image, uint32_t unit, int slots)
{
    for (int slot = 0; slot < slots; slot++)
        if (!image[unit + UNIT_CARGO + (uint32_t)slot])
            return 0;
    return 1;
}

/* $248A6: anything that is not a crab, barge or layer counts as full */
uint32_t transporter_full(uint8_t *image, uint32_t unit)
{
    switch (image[unit + UNIT_TYPE]) {
    case CRAB:
        return slots_full(image, unit, CRAB_SLOTS);
    case BARGE:
        return slots_full(image, unit, CARGO_SLOTS);
    case LAYER:
        return slots_full(image, unit, LAYER_SLOTS);
    default:
        return 1;
    }
}

/* $247EE: the unit is parked on candidate `index` of the shooter lists for an evaluation (a barge's both
 * hexes on the same one), its position saved for restore_unit_pos as sign-extended words */
void move_unit_temp(uint8_t *image, uint32_t unit, int16_t index)
{
    uint32_t entry = (uint32_t)((int32_t)index * 2) + 1;         /* the low byte of the candidate's word */
    wr16(image + SAVED_COL, (uint16_t)(int8_t)image[unit + UNIT_COL]);
    wr16(image + SAVED_ROW, (uint16_t)(int8_t)image[unit + UNIT_ROW]);
    image[unit + UNIT_COL] = image[SHOOTER_COLS + entry];
    image[unit + UNIT_ROW] = image[SHOOTER_ROWS + entry];
    if (image[unit + UNIT_TYPE] == BARGE) {
        wr16(image + SAVED_COL2, (uint16_t)(int8_t)image[unit + UNIT_COL2]);
        wr16(image + SAVED_ROW2, (uint16_t)(int8_t)image[unit + UNIT_ROW2]);
        image[unit + UNIT_COL2] = image[SHOOTER_COLS + entry];
        image[unit + UNIT_ROW2] = image[SHOOTER_ROWS + entry];
    }
}

/* $24876: the low bytes of the saved words */
void restore_unit_pos(uint8_t *image, uint32_t unit)
{
    image[unit + UNIT_COL] = image[SAVED_COL + 1];
    image[unit + UNIT_ROW] = image[SAVED_ROW + 1];
    if (image[unit + UNIT_TYPE] == BARGE) {
        image[unit + UNIT_COL2] = image[SAVED_COL2 + 1];
        image[unit + UNIT_ROW2] = image[SAVED_ROW2 + 1];
    }
}

/* $24674: the player's crabs and barges that are empty or carry ore, into the candidate lists, as
 * ai_find_shooters does for shooters (an astronef passenger once per intact turret of its slot, no cap).
 * *out_count = the entries; returns the carriers. */
int16_t ai_find_carriers(uint8_t *image, int16_t player, uint32_t out_count)
{
    uint32_t unit = be32(image + UNIT_FIRST_PTR);
    int16_t entries = 0, carriers = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = image[unit + UNIT_TYPE];
        if (image[unit + UNIT_OWNER] != (uint16_t)player || (type != BARGE && type != CRAB))
            continue;
        if (!(uint16_t)unit_empty(image, unit) && !(uint16_t)unit_carries_ore(image, unit))
            continue;
        int added = candidate_unless_aboard(image, unit, &entries);
        if (added != CANDIDATE_ABOARD) {
            carriers += (int16_t)added;
            continue;
        }
        turret_candidates(image, unit, &entries);
        carriers++;
    }
    wr16(image + out_count, (uint16_t)entries);
    return carriers;
}
