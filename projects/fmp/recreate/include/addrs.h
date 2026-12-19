/* The original program's addresses the C still names -- Ghidra addresses (image offset + load base 0x10000), named as
 * in ../../names.txt -- and what each becomes in the two builds:
 *
 *   - the PINNED build (-DFMP_PINNED: the splice, atari/splice/, and the standalone program, atari/standalone/) keeps
 *     the original's address map, so an address is the original's, relocated: a reference to a symbol the link puts
 *     at 0 (fmp_ghidra_zero), which the compiler emits as a 32-bit relocation the link turns into a GEMDOS fixup;
 *   - the RELEASE build (no FMP_PINNED: atari/release/) has no such map: FMP_ADDR does not exist there, and each named
 *     use below becomes a symbol of the C, so the program loads and runs anywhere.
 *
 * Spliced into EMBLEMES.TOS instead (the editor's C with this library C: atari/splice/target.py), the addresses are
 * still FULL.PRG's as written here; the splice moves each to the EMBLEMES.TOS routine or global of the same name,
 * and refuses one it has no name for. */
#ifndef FMP_ADDRS_H
#define FMP_ADDRS_H

#include <stdint.h>

#define FMP_A4  0x30e6eu                         /* the original's small-model data base (crt0_set_a4), DATA + 0x7ffe */

/* EMB_SITE(pc): a wait site or stop the emblem editor's own C names (an EMBLEMES.TOS address), tagged apart from the
 * FULL.PRG sites the game's library C names: the editor's splice rings it as it is and moves the others
 * (atari/splice/sched_target.c). Only the doorbell reads the tag; FULL.PRG's C never uses it. */
#define EMB_SITE_TAG        0x80000000u
#define EMB_SITE(pc)        ((uint32_t)(pc) | EMB_SITE_TAG)

#ifdef FMP_PINNED
extern unsigned char fmp_ghidra_zero[];
#define FMP_ADDR(ghidra_address)  ((uint32_t)(unsigned long)(fmp_ghidra_zero + (ghidra_address)))
#endif

/* A routine's entry the program hands out -- an exception vector, a VBL slot, a Supexec routine, a mover another
 * routine compares: pinned, the original's entry (where the splice keeps a jump to the routine's stub); in the
 * release build the stub itself, fmp_splice_<name> (atari/splice/splice.py: it keeps the registers the caller --
 * an interrupt, TOS -- counts on, and ends an interrupt with its rte). FMP_ENTRY_DECLARE(name) once beside it. */
#define FMP_ENTRY_DECLARE(name)  extern char fmp_splice_##name[]
#ifdef FMP_PINNED
#define FMP_ENTRY(ghidra_address, name)  FMP_ADDR(ghidra_address)
#else
#define FMP_ENTRY(ghidra_address, name)  ((uint32_t)(unsigned long)fmp_splice_##name)
#endif

/* An address the program only compares, never follows (a token): pinned, the original's; in the release build any
 * address of its own, a byte fmp_token_<name> (FMP_TOKEN_DEFINE(name), once, in the file that compares it) */
#define FMP_TOKEN_DEFINE(name)   const char fmp_token_##name
#ifdef FMP_PINNED
#define FMP_TOKEN(ghidra_address, name)  FMP_ADDR(ghidra_address)
#else
#define FMP_TOKEN(ghidra_address, name)  ((uint32_t)(unsigned long)&fmp_token_##name)
#endif

/* The original's data the C points at without defining it (the 8x8 font): pinned, its address; in the release build
 * a symbol of the data the release build extracts from the original program (atari/release/, not committed, as
 * atari/standalone/data.S is not), fmp_data_<name>. FMP_DATA_DECLARE(name) once beside it. */
#define FMP_DATA_DECLARE(name)   extern unsigned char fmp_data_##name[]   /* written: fixup_font_glyphs */
#ifdef FMP_PINNED
#define FMP_DATA(ghidra_address, name)   FMP_ADDR(ghidra_address)
#else
#define FMP_DATA(ghidra_address, name)   ((uint32_t)(unsigned long)fmp_data_##name)
#endif

#endif
