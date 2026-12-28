/* The release build's start and exit under TOS (src/desktop.c): from the AUTO folder or the desktop, from floppies or a
 * hard disk, and back to TOS as the program found it. The original boots from its own disk, takes the machine and never
 * gives it back ("RESET YOUR COMPUTER"). The pinned builds keep that: none of this is compiled there. */
#ifndef FMP_DESKTOP_H
#define FMP_DESKTOP_H

#include <stdint.h>

#ifndef FMP_PINNED
/* the free memory the game wants in one block once loaded, from its Mallocs (STATUS.md "Hard disk, steps 2 to 4"): the
 * intro holds 314,953 bytes with its music, a new game about 318,000 with the set-up screen's emblem dialog open.
 * desktop_enter refuses to start with less; what the STE's extras take must leave it (src/ste.c, ste_buffer) */
#define MEMORY_WANTED_KB    320
/* fmp_main's first call: the machine and the game's files checked (a message and back to TOS when the game cannot run),
 * the screen in low resolution, what desktop_leave puts back kept */
void desktop_enter(void);
/* everything the game took handed back to TOS, then the end of the program */
void desktop_leave(void) __attribute__((noreturn));

#define SCANCODE_UNDO       0x61
#define SCANCODE_K          0x25                 /* the same key on every layout, and no hotkey of the game's */
int quit_key(uint8_t key);                       /* the two keys that ask to quit: Undo and K */
void ask_quit(void);                             /* "QUIT THE GAME ?" over the screen: Y leaves, any other input comes back */
/* a quit key pressed in a computer's turn (timer_c_handler notes it, as the original's S for a save): asked after it */
extern volatile uint8_t quit_requested;
#endif

#endif
