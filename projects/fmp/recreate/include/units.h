/* Cargo, unit lists and rect tables (src/units.c, src/ai_tactics.c, src/actions.c). */
#ifndef FMP_UNITS_H
#define FMP_UNITS_H

#include <stdint.h>

#include "fmp.h"

#define UNIT_LIST_SPAN      0x48        /* sort_unit_list / count_unit_list walk 72 bytes of the 73 */
#define RECT_TABLE_STRIDE   10          /* find_rect_at's {id, x0, x1, y0, y1} */
#define RECT_TABLE_END      0xffff      /* an id of -1 ends the table (translate_rect_table copies it too) */

int16_t str_length(const char *text);                                                 /* $17A2C, native */
int16_t first_free_cargo_slot(const uint8_t *unit);                                   /* $17A50, native */
void compact_cargo(uint8_t *unit);                                                    /* $17A82, native */
int16_t can_drop_at(int16_t col, int16_t row, int16_t unit_no);                       /* $17D2A, native */
void build_unit(uint8_t *list, int16_t unit_no, int16_t index, int16_t slot);         /* $17E4C, native */
void translate_rect_table(int16_t dx, int16_t dy, uint8_t *dst, const uint8_t *src);  /* $17BD0, native */
void sort_unit_list(uint8_t *list);                                                   /* $17F8C, native */
int16_t count_unit_list(const uint8_t *list);                                         /* $17FE2, native */
uint32_t unit_carries_ore(const uint8_t *unit);                                         /* $20EAA */
int16_t count_ore_aboard(const uint8_t *unit);                                          /* $20F72 */
int16_t find_unit_of_type(int16_t player, int16_t type);                                /* $23B5A */
void spend_action_point(void);                                                          /* $22808 */
uint32_t adjacent_pontoon(int16_t col, int16_t row);                                  /* $180A0, native */
void drop_unconnected_pontoons(void);                                                 /* $18010, native */
int16_t pick_up_at(int16_t col, int16_t row, int16_t player);                         /* $17C2E, native */

#endif
