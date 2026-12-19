/* The emblem editor (EMBLEMES.TOS), rebuilt to run inside FULL.PRG (STATUS.md, "The emblem editor in FULL.PRG").
 * Its C is verified spliced into EMBLEMES.TOS (atari/splice/target.py's EMBLEMES profile, emblemes/catalog.py); its
 * own globals are pinned there with EMB_AT (include/fmp_at.h). Addresses below are EMBLEMES.TOS's
 * (../emblemes/names.txt). */
#ifndef FMP_EMBLEM_H
#define FMP_EMBLEM_H

#include <stdint.h>

#define EMBLEM_UNDO_BYTES   0x202                /* the bank's offset word and its one sprite: what undo copies */
#define GRID_CELL_SPAN      3                    /* a zoomed cell's far corner from its near one (cells 5 px apart) */

extern uint8_t *emblem_bank;                     /* $1571E: the emblem being edited, a 600-byte sprite bank */
extern uint8_t *undo_bank;                       /* $15722: its copy for undo */

void save_undo(void);                                                                   /* $10906 */
void restore_undo(void);                                                                /* $10924 */
void draw_grid_cell(int16_t x, int16_t y, int16_t colour);                              /* $10942 */

#endif
