/* FULL.PRG addresses the reconstruction touches — Ghidra addresses (image offset + load base 0x10000),
 * named as in ../../names.txt. A core reaches them through the image (machine.h); on target the image
 * base is 0, so the same numbers are the real addresses. */
#ifndef FMP_ADDRS_H
#define FMP_ADDRS_H

#include <stdint.h>

/* An address INSIDE the original program, for a core to add to `image`. On the host it is the number
 * itself. In the spliced ST build (atari/splice/, FMP_TARGET) `image` is 0 and the program sits wherever
 * GEMDOS loaded it, so the address has to be relocated like any pointer in the .PRG: it becomes a
 * reference to a symbol the splice linker script puts at 0, which the compiler emits as a 32-bit
 * relocation the splice turns into a GEMDOS fixup. */
#ifdef FMP_TARGET
extern unsigned char fmp_ghidra_zero[];
#define FMP_ADDR(ghidra_address)  ((uint32_t)(unsigned long)(fmp_ghidra_zero + (ghidra_address)))
#else
#define FMP_ADDR(ghidra_address)  (ghidra_address)
#endif

/* The small-model data base, set by crt0_set_a4 ($28CF8). A register value the tests load, never added to
 * `image` by a core, so it needs no FMP_ADDR. */
#define FMP_A4  0x30e6eu

/* Per-player pointer arrays, indexed by player 1..4 (slot 0 unused) */
#define PLAYER_BUFFER_378  FMP_ADDR(0x2ac76u)
#define PLAYER_BUFFER_100  FMP_ADDR(0x2ac8au)

/* main_menu's hit rectangles (find_rect_at's table format) */
#define MAIN_MENU_BUTTONS  FMP_ADDR(0x28eaeu)

#endif
