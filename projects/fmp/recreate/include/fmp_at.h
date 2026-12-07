/* FMP_AT(address): where a native C definition of the program's data sits in the ORIGINAL program.
 *
 *     FMP_AT(0x2ac76) uint8_t *ai_hex_scores[MAX_PLAYERS + 1];        // players 1..4, slot 0 unused
 *     FMP_AT(0x29e34) const uint8_t ai_command_sizes[3] = {0, 8, 5};
 *
 * The native C names the program's tables, strings and globals and defines them next to the code that uses them.
 * The address is what verifies them, and it means nothing to the program itself:
 *
 *   - the PINNED build (-DFMP_PINNED: the splice, atari/splice/splice.py, which test_splice.py runs against the
 *     original on Musashi) puts each definition in a section of its own, `.fmp.at.<address>`, linked AT that
 *     address. The original's code and the C then share every global, and the build refuses a definition whose
 *     initial bytes are not the original's there (a pointer counts as equal when the original relocates it to the
 *     same address);
 *   - the RELOCATABLE build (no FMP_PINNED) ignores it: the definition is ordinary data, linked wherever the linker
 *     puts it, and the program loads anywhere.
 *
 * Write the address exactly as names.txt has it, lower-case hex with its 0x (the section name is built from the
 * spelling). One definition per address. What a pinned table points to must be pinned too: a string literal goes
 * wherever the compiler puts it, so a table of the original's strings points at pinned char arrays, each at its own
 * address (the check refuses a pointer to anywhere but the original's target). */
#ifndef FMP_AT_H
#define FMP_AT_H

#if defined(FMP_PINNED)
#define FMP_AT(address) __attribute__((section(".fmp.at." #address), used))
#else
#define FMP_AT(address)
#endif

#endif
