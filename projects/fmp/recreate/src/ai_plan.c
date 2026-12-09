/* ai_plan module: the carriers the computer plans with, and a unit parked on a candidate hex for an evaluation,
 * verified against the original on the target (make test; gen_cargo.py and the AI batches). Native (batch 141): the
 * candidate hexes and the saved position are defined here, pinned (include/fmp_at.h); a unit is its record. */
#include "machine.h"
#include "fmp_at.h"
#include "cargo.h"
#include "players.h"
#include "units.h"

FMP_AT(0x2b678) int16_t shooter_cols[CANDIDATES];
FMP_AT(0x2b876) int16_t shooter_rows[CANDIDATES];
FMP_AT(0x2bb06) int16_t saved_col;
FMP_AT(0x2bb08) int16_t saved_row;
FMP_AT(0x2bb0a) int16_t saved_col2;
FMP_AT(0x2bb0c) int16_t saved_row2;

static uint32_t slots_full(const uint8_t *unit, int slots)
{
    for (int slot = 0; slot < slots; slot++)
        if (!unit[UNIT_CARGO + slot])
            return 0;
    return 1;
}

/* $248A6: anything that is not a crab, barge or layer counts as full */
uint32_t transporter_full(const uint8_t *unit)
{
    switch (unit[UNIT_TYPE]) {
    case CRAB:
        return slots_full(unit, CRAB_SLOTS);
    case BARGE:
        return slots_full(unit, CARGO_SLOTS);
    case LAYER:
        return slots_full(unit, LAYER_SLOTS);
    default:
        return 1;
    }
}

/* candidate `index`'s column or row: the low byte of its word (the index a signed word, as `add.w`) */
static uint8_t candidate_byte(const int16_t *table, int16_t index)
{
    return ((const uint8_t *)table)[(int32_t)index * 2 + 1];
}

/* $247EE: the unit is parked on candidate `index` of the shooter lists for an evaluation (a barge's both hexes on the
 * same one), its position saved for restore_unit_pos as sign-extended words */
void move_unit_temp(uint8_t *unit, int16_t index)
{
    saved_col = (int8_t)unit[UNIT_COL];
    saved_row = (int8_t)unit[UNIT_ROW];
    unit[UNIT_COL] = candidate_byte(shooter_cols, index);
    unit[UNIT_ROW] = candidate_byte(shooter_rows, index);
    if (unit[UNIT_TYPE] == BARGE) {
        saved_col2 = (int8_t)unit[UNIT_COL2];
        saved_row2 = (int8_t)unit[UNIT_ROW2];
        unit[UNIT_COL2] = candidate_byte(shooter_cols, index);
        unit[UNIT_ROW2] = candidate_byte(shooter_rows, index);
    }
}

/* $24876: the low bytes of the saved words */
void restore_unit_pos(uint8_t *unit)
{
    unit[UNIT_COL] = (uint8_t)saved_col;
    unit[UNIT_ROW] = (uint8_t)saved_row;
    if (unit[UNIT_TYPE] == BARGE) {
        unit[UNIT_COL2] = (uint8_t)saved_col2;
        unit[UNIT_ROW2] = (uint8_t)saved_row2;
    }
}

/* $24674: the player's crabs and barges that are empty or carry ore, into the candidate lists, as ai_find_shooters does
 * for shooters (an astronef passenger once per intact turret of its slot, no cap). *out_count = the entries; returns
 * the carriers. (unit_empty, unit_carries_ore and the two candidate helpers are ai_tactics.c's, still on the image
 * model.) */
int16_t ai_find_carriers(int16_t player, int16_t *out_count)
{
    uint8_t *unit = unit_first;
    int16_t entries = 0, carriers = 0;
    for (int16_t n = 1; n < UNIT_COUNT; n++, unit += 1u << UNIT_RECORD_SHIFT) {
        uint8_t type = unit[UNIT_TYPE];
        if (unit[UNIT_OWNER] != (uint16_t)player || (type != BARGE && type != CRAB))
            continue;
        uint32_t record = LEGACY_ADDRESS(unit);
        if (!(uint16_t)unit_empty(LEGACY_IMAGE, record) && !(uint16_t)unit_carries_ore(LEGACY_IMAGE, record))
            continue;
        int added = candidate_unless_aboard(LEGACY_IMAGE, record, &entries);
        if (added != CANDIDATE_ABOARD) {
            carriers += (int16_t)added;
            continue;
        }
        turret_candidates(LEGACY_IMAGE, record, &entries);
        carriers++;
    }
    *out_count = entries;
    return carriers;
}
