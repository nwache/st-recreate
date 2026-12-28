/* The release build's reuse of its start: the code that only the menu runs (the emblem editor, the checks of
 * desktop_enter) is linked in one piece (atari/release/merge.py), and once the menu is left its memory holds the
 * intro's sample, then the game's tables. Nothing of it runs again: the game ends in desktop_leave, never in the menu. */
#ifndef FMP_START_MEMORY_H
#define FMP_START_MEMORY_H

#include <stdint.h>

#ifndef FMP_PINNED
void start_memory_open(void);                    /* the menu is left: all of the start's memory free (again) */
uint8_t *start_memory(uint32_t bytes);           /* `bytes` of it, even; 0 when they do not fit, or before start_memory_open */
#endif

#endif
