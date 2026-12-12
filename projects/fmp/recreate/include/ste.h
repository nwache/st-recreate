/* The STE's extras for the release build (src/ste.c, src/ste_sound.c): DMA sound, and the blitter's detection and key.
 *
 * WHICH BUILDS. Only the release build defines FMP_STE (atari/release/release.py; `--no-ste` leaves it out, and that
 * program is byte for byte the classic one). The pinned builds -- the splice and the standalone program, which
 * test_splice compares with the original -- never do: the C they compile is the original's behaviour, with no hook
 * below. A host build (Linux, BSD, later) has no FMP_STE either.
 *
 * WHAT IT DOES. At start-up ste_detect finds each feature (DMA sound: the _SND cookie's bit 1; the blitter: XBIOS
 * Blitmode, on a TOS that has it) and turns on every one found. DMA sound then plays the sample player's sounds
 * (src/ste_sound.c). THE BLITTER IS ONLY DETECTED AND SWITCHED SO FAR: no drawing reads STE_USING(STE_BLITTER) yet.
 * During the game the keys toggle the features, by the state logic in ste_key; a key for a feature the machine lacks
 * is left to the game, as on the original (which ignores it). The screen's colour 0 flashes green when the key turned
 * something on, red when it turned it off. Not saved. STATUS.md "The STE's DMA sound". */
#ifndef FMP_STE_H
#define FMP_STE_H

#include <stdint.h>

#define STE_BLITTER         1                    /* ste_present / ste_enabled bits */
#define STE_DMA_SOUND       2
#define STE_ALL             (STE_BLITTER | STE_DMA_SOUND)

/* the keys (Atari scancodes: the same keys on QWERTY and AZERTY, which keyboard_remap leaves alone) */
#define STE_KEY_BLITTER     0x2f                 /* V */
#define STE_KEY_DMA_SOUND   0x2e                 /* C */
#define STE_KEY_BOTH        0x2d                 /* X */

#ifdef FMP_STE
extern uint8_t ste_present;                      /* the features this machine has (ste_detect) */
extern volatile uint8_t ste_enabled;             /* ...and those in use: a subset of ste_present */
extern volatile uint8_t ste_typing;              /* nonzero while a text field takes the keys (input_text_field) */
void ste_detect(void);
int ste_key(uint8_t code);                       /* the keyboard interrupt's raw scancode: 1 when it was one of ours */
void ste_vbl(void);                              /* the flash's end and the DMA's refill, from the VBL routine */
void ste_sound_started(void);                    /* src/ste_sound.c: start_timer_a's tail */
void ste_timer_rate(uint16_t rate);              /* ...set_timer_a_rate's word */
void ste_sound_vbl(void);
int32_t ste_sound_init_sv(void);                 /* ...the LMC1992 set, at start-up (supervisor) */
#define STE_USING(feature)  (ste_enabled & (feature))
#else
#define STE_USING(feature)  0
#endif

#endif
