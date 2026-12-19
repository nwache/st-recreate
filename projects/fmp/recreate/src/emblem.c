/* The emblem editor (EMBLEMES.TOS): its own routines, verified spliced into EMBLEMES.TOS (make test; emblemes/test/
 * gen_emblem1.py). The library it calls is the game's C (crt_memmove, ...), which the editor shares routine for
 * routine (tools/compare_routines.py). */
#include <stdint.h>
#include "fmp_at.h"
#include "emblem.h"
#include "crt0.h"
#include "gfx.h"

EMB_AT(0x1571e) uint8_t *emblem_bank;
EMB_AT(0x15722) uint8_t *undo_bank;

/* $10906: the emblem's first EMBLEM_UNDO_BYTES copied into undo_bank (crt_memmove: source first) */
void save_undo(void)
{
    crt_memmove(emblem_bank, undo_bank, EMBLEM_UNDO_BYTES);
}

/* $10924: undo_bank's copy put back over the emblem */
void restore_undo(void)
{
    crt_memmove(undo_bank, emblem_bank, EMBLEM_UNDO_BYTES);
}

/* $10942: one cell of the zoomed grid at (x, y), GRID_CELL_SPAN pixels across and down, in colour (fill_rect) */
void draw_grid_cell(int16_t x, int16_t y, int16_t colour)
{
    fill_rect(x, y, (int16_t)(x + GRID_CELL_SPAN), (int16_t)(y + GRID_CELL_SPAN), colour);
}
