/* The STE's extras for the release build (src/ste.c, src/ste_sound.c, src/ste_blit.c): DMA sound and the blitter.
 *
 * WHICH BUILDS. Only the release build defines FMP_STE (atari/release/release.py; `--no-ste` leaves it out, and that
 * program is byte for byte the classic one). The pinned builds -- the splice and the standalone program, which
 * test_splice compares with the original -- never do: the C they compile is the original's behaviour, with no hook
 * below. A host build (Linux, BSD, later) has no FMP_STE either.
 *
 * WHAT IT DOES. At start-up ste_detect finds each feature (DMA sound: the _SND cookie's bit 1; the blitter: XBIOS
 * Blitmode, on a TOS that has it) and turns on every one found, but for the DMA sound when its ring does not fit in
 * memory (the PSG plays; without the memory for its mask, the blitter leaves the sprites to the 68000). DMA sound plays the sample player's sounds
 * (src/ste_sound.c); the blitter does the screen copies and the large shifted sprites, where it measured faster than
 * the 68000 (src/ste_blit.c; the rest stays the 68000's).
 * During the game the keys toggle the features, by the state logic in ste_key; a key for a feature the machine lacks
 * is left to the game, as on the original (which ignores it). The screen's colour 0 flashes green when the key turned
 * something on, red when it turned it off. Not saved. STATUS.md "The STE's DMA sound", "The STE's blitter". */
#ifndef FMP_STE_H
#define FMP_STE_H

#include <stdint.h>

#define STE_BLITTER         1                    /* ste_present / ste_enabled bits */
#define STE_DMA_SOUND       2
#define STE_ALL             (STE_BLITTER | STE_DMA_SOUND)   /* what the keys switch */
#define STE_VIDEO           4                    /* ste_present: the STE's video (its fine scroll: src/playfield.c) */

/* the keys (Atari scancodes: the same keys on QWERTY and AZERTY, which keyboard_remap leaves alone) */
#define STE_KEY_BLITTER     0x2f                 /* V */
#define STE_KEY_DMA_SOUND   0x2e                 /* C */
#define STE_KEY_BOTH        0x2d                 /* X */

#ifdef FMP_STE
extern uint8_t ste_present;                      /* the features this machine has (ste_detect) */
extern volatile uint8_t ste_enabled;             /* ...and those in use: a subset of ste_present */
extern volatile uint8_t ste_typing;              /* nonzero while a text field takes the keys (input_text_field) */
void ste_detect(void);
uint8_t *ste_buffer(uint32_t bytes);             /* a Malloc block that leaves the game its memory, else 0 */
int ste_key(uint8_t code);                       /* the keyboard interrupt's raw scancode: 1 when it was one of ours */
void ste_vbl(void);                              /* the flash's end and the DMA's refill, from the VBL routine */
void ste_sound_started(void);                    /* src/ste_sound.c: start_timer_a's tail */
void ste_timer_rate(uint16_t rate);              /* ...set_timer_a_rate's word */
void ste_sound_vbl(void);
void ste_sound_stop_sv(void);                    /* ...the DMA stopped, at the program's end (supervisor) */
int32_t ste_sound_init_sv(void);                 /* ...the LMC1992 set, at start-up (supervisor) */
int ste_sound_alloc(void);                       /* ...the DMA's ring, at start-up: 0 when there is no room for it */
/* src/ste_blit.c */
void ste_blit_alloc(void);                       /* the sprites' mask, at start-up (without it the 68000 draws them) */
int ste_blitter_free(void);                      /* 1: the blitter on, and no PSG sample needing its 65 us ticks */
/* ...each 1 when the blitter did the drawing, 0 when the caller's 68000 code must */
int ste_blit_window(const uint8_t *source, uint16_t row_bytes, uint16_t groups, uint16_t from, uint16_t skew, uint16_t rows,
                    uint8_t *dst);
int ste_blit_copy(const uint8_t *src, uint8_t *dst, uint32_t bytes);
int ste_blit_rect(const uint8_t *src, uint16_t src_stride, uint8_t *dst, uint16_t dst_stride, uint16_t groups,
                  uint16_t rows);
int ste_blit_sprite(uint8_t *dst, const uint8_t *src, int16_t shift, int16_t last_group, int16_t last_row, int opaque,
                    uint16_t left, uint16_t right, int16_t source_skip);
#if defined(FMP_STE_SELFTEST) || defined(FMP_MAP_SELFTEST)
void ste_window_c(const uint8_t *source, uint16_t row_bytes, uint16_t groups, uint16_t from, uint16_t skew, uint16_t rows,
                  uint8_t *dst);                 /* the test builds' C reference for ste_blit_window */
#endif
#ifdef FMP_STE_SELFTEST
extern volatile uint32_t ste_selftest_result;    /* the test build's blitter-against-68000 comparison (src/ste_blit.c) */
extern volatile uint32_t ste_selftest_blits;     /* ...and how many sprites the blitter drew in it */
void ste_selftest(void);
#endif
#define STE_USING(feature)  (ste_enabled & (feature))
#define STE_BLITTER_FREE()  ste_blitter_free()
#else
#define STE_USING(feature)  0
#define STE_BLITTER_FREE()  0
#endif

#endif
