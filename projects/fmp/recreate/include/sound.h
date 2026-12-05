/* The sound module's C side (src/sound.c). The sample player and the music interrupt are asm and stay
 * the original's. */
#ifndef FMP_SOUND_H
#define FMP_SOUND_H

#include <stdint.h>

#include "fmp.h"

#define SAMPLE_READ_PTR     FMP_ADDR(0x255a8u)   /* long, in the TEXT: the sample IRQ's read pointer */
#define SAMPLE_END_PTR      FMP_ADDR(0x255a4u)   /* long, in the TEXT: where the IRQ stops */
#define SAMPLE_START        FMP_ADDR(0x2bb12u)   /* long: the current sample's start */
#define SAMPLE_END          FMP_ADDR(0x2bb0eu)   /* long: ...and end */
#define SAMPLE_REPEATS      FMP_ADDR(0x2bb1cu)   /* word: passes left; SAMPLE_LOOPING plays until stopped */
#define SAMPLE_PLAYING      FMP_ADDR(0x2ab8au)   /* word */
#define SAMPLE_LOOPING      0xff
#define MUSIC_ON            FMP_ADDR(0x2babau)   /* byte: the music's mode (0 off, MUSIC_LOOPING, else one pass); stop_music clears it */
#define MUSIC_LOOPING       1                    /* MUSIC_ON's mode that goes back to the first step (start_music's) */

/* a busy-wait on SAMPLE_PLAYING (the sample IRQ clears it) at the original's wait `site`: until it reads 0; 0 when
 * the kit's wait cap ran out (the case is void). On target the IRQ really clears it. */
int sample_waited_out(uint8_t *image, uint32_t site);
void stop_sample(uint8_t *image);                                                      /* $24A24 */
void rewind_sample(uint8_t *image);                                                    /* $24A0E */
void stop_looping_sample(uint8_t *image);                                              /* $249F2 */
#define MUSIC_BLOCK         FMP_ADDR(0x2bb48u)   /* pointer: the loaded music, Malloc'd */
#define MUSIC_NAME          FMP_ADDR(0x26080u)   /* "musique", in TEXT */
#define MUSIC_ORDER         FMP_ADDR(0x2a126u)   /* byte per step: the musique.pak entry it plays, 0xff ends */
#define MUSIC_ORDER_END     0xff
#define MUSIC_STEPS         FMP_ADDR(0x29f46u)   /* 10-byte steps: sample pointer, length, rate; a 0 pointer ends */
#define MUSIC_STEP_BYTES    10
#define MUSIC_STEP_LENGTH   4                    /* a step's long: its sample's length in bytes */
#define MUSIC_STEP_RATE     8                    /* ...and its word: Timer A's rate */
#define MUSIC_ENTRIES_BYTES 48                   /* load_music's frame array for musique.pak's entry pointers */
#define SOUNDS_NAME         FMP_ADDR(0x255d4u)   /* "sonful", in TEXT */
#define SOUND_SAMPLES       FMP_ADDR(0x2b214u)   /* sonful.pak's entry pointers, written in place */
#define SOUNDS_BLOCK        FMP_ADDR(0x2b210u)   /* pointer: sonful.pak's block */
void load_sounds(uint8_t *image);                                                      /* $255B8 */
void load_music(uint8_t *image);                                                       /* $26012 */
void unload_music(uint8_t *image);                                                     /* $26088 */
#define UNLOAD_MUSIC_WAIT_PC 0x26090u            /* its wait for the current sample's end (SAMPLE_PLAYING) */
void stop_music(uint8_t *image);                                                       /* $26000 */
void sfx_none(uint8_t *image);                                                         /* $257EA */

/* ---- the MFP 68901 and the YM2149, as the sample player drives them (the kit's 24-bit bus addresses) ---- */
#define MFP_IERA            0xfffa07u            /* interrupt enable A */
#define MFP_IERB            0xfffa09u
#define MFP_IMRA            0xfffa13u            /* interrupt mask A */
#define MFP_IMRB            0xfffa15u
#define MFP_VR              0xfffa17u            /* vector register */
#define MFP_TACR            0xfffa19u            /* Timer A control */
#define MFP_TADR            0xfffa1fu            /* Timer A data */
#define MFP_TIMER_A_BIT     5                    /* Timer A's bit in IERA / IMRA */
#define MFP_VR_SOFTWARE_EOI_BIT 3                /* VR's S bit: clear = automatic end of interrupt */
#define MFP_SAVED_IERA      FMP_ADDR(0x255b0u)   /* save_mfp_state's bytes, in TEXT: IERA, IERB, IMRA, IMRB, TADR, TACR, VR */
#define MFP_SAVED_IERB      FMP_ADDR(0x255b1u)
#define MFP_SAVED_IMRA      FMP_ADDR(0x255b2u)
#define MFP_SAVED_IMRB      FMP_ADDR(0x255b3u)
#define MFP_SAVED_TADR      FMP_ADDR(0x255b4u)
#define MFP_SAVED_TACR      FMP_ADDR(0x255b5u)
#define MFP_SAVED_VR        FMP_ADDR(0x255b6u)
#define YM_TONE_FIRST       0                    /* the YM2149's tone periods, registers 0-5 */
#define YM_TONE_LAST        5
#define YM_MIXER            7
#define YM_MIXER_ALL_OFF    0xff
#define YM_VOLUME_A         8
#define YM_VOLUME_C         10
void enable_timer_a(uint8_t *image);                                                   /* $254A4 */
void ym_silence_all(uint8_t *image);                                                   /* $254BE */
void restore_mfp_state(uint8_t *image);                                                /* $2552A */
void save_mfp_state(uint8_t *image);                                                   /* $25560 */
#define MFP_TIMER_STOP      0                    /* TACR values: stopped, then delay mode with /4 or /16 */
#define MFP_TIMER_DIV_4     1
#define MFP_TIMER_DIV_16    3
#define TIMER_A_SLOW_RATE   0xff                 /* set_timer_a_rate: from here on the /16 branch */
#define TIMER_A_VECTOR      0x134u               /* the MFP Timer A interrupt's vector (absolute) */
void set_timer_a_rate(uint8_t *image, uint32_t rate);                                  /* $25470 (glue) */
void set_timer_a_vector(uint8_t *image, uint32_t handler);                             /* $25462 (glue) */
#define SAMPLE_RATE         FMP_ADDR(0x2bb18u)   /* word: Timer A's rate (set_timer_a_rate) */
#define SAMPLE_MODE         FMP_ADDR(0x2bb1au)   /* word: play_sample's mode; nonzero = sample_irq_repeat */
#define MUSIC_SEQUENCE      FMP_ADDR(0x2bab6u)   /* pointer: the music's first step (MUSIC_STEP_BYTES each) */
#define MUSIC_SEQ_PTR       FMP_ADDR(0x255acu)   /* pointer, in TEXT: the step music_irq plays next */
#define TIMER_A_IDLE_IRQ    FMP_ADDR(0x24b00u)   /* the sample player's Timer A handlers (asm): a bare rte, */
#define SAMPLE_IRQ_ONCE     FMP_ADDR(0x24b02u)   /* ...one pass, */
#define SAMPLE_IRQ_REPEAT   FMP_ADDR(0x24b5au)   /* ...SAMPLE_REPEATS passes, */
#define MUSIC_IRQ           FMP_ADDR(0x24bd6u)   /* ...the music's steps */
void start_sample_sv(uint8_t *image);                                                  /* $24A38 */
void start_music_sv(uint8_t *image);                                                   /* $24A9E */
#define START_SAMPLE_SV     FMP_ADDR(0x24a38u)   /* the two starts' entries, for Supexec */
#define START_MUSIC_SV      FMP_ADDR(0x24a9eu)
#define SAMPLE_PITCH_STEP   FMP_ADDR(0x2bb1eu)   /* word: added to SAMPLE_RATE at each repeat (when nonzero) */
#define SAMPLE_CURRENT_ID   FMP_ADDR(0x2baceu)   /* word: the sfx id play_sample started last */
#define SFX_ID_STEP         1                    /* play_move_sound: the sfx id it lets finish */
#define SAMPLE_STARTED      FMP_ADDR(0x2bb16u)   /* word: play_sample sets it 1; nothing in the program reads it */
enum sample_wait {                               /* play_sample's wait_mode, when a sample is already playing: */
    SAMPLE_WAIT_FOR_END,                         /* ...wait for it to end */
    SAMPLE_CUT,                                  /* ...stop it, wait, start */
    SAMPLE_SKIP,                                 /* ...play nothing */
    SAMPLE_RESTART_SAME,                         /* ...the same id: rewind it in place; another: as SAMPLE_CUT */
};
void play_sample(uint8_t *image, uint32_t data, uint32_t length, int16_t rate, int16_t mode, int16_t repeats,
                 int16_t wait_mode, int16_t pitch_step, int16_t sfx_id);                /* $24918 */
void start_music(uint8_t *image, uint32_t sequence);                                    /* $25FDE */
#define SOUND_LENGTHS       FMP_ADDR(0x2966cu)   /* long per sonful.pak entry: its sample's length */
#define SOUND_ENTRY_BYTES   4                    /* SOUND_SAMPLES' and SOUND_LENGTHS' stride */
#define SAMPLE_MODE_ONCE    0                    /* play_sample's mode: one pass (sample_irq_once) */
#define SAMPLE_MODE_REPEAT  1                    /* ...or `repeats` passes (sample_irq_repeat) */
#define SFX_RATE            0x9c                 /* the effects' Timer A rates (set_timer_a_rate: below 0xff, /4) */
#define SFX_RATE_LOW        0xfa                 /* a longer count, a lower pitch (still /4) */
#define SFX_RATE_09_B       0x96                 /* sfx_09_b's, sfx_12_short_b's */
#define SFX_RATE_12_SHORT_B 0xf6
#define SFX_08_LENGTH       0x23f0               /* the effects that play a sample's head, not its sonful.pak length */
#define SFX_12_SHORT_LENGTH 0x1f4
#define SFX_09_REPEATS      5
#define SFX_09_PITCH_STEP   20                   /* sfx_09 takes it off the count at each pass (pitch up), sfx_09_b adds it */
#define SFX_12_SHORT_REPEATS 30
#define SFX_12_SHORT_PITCH_STEP 3                /* sfx_12_short adds it (pitch down), sfx_12_short_b takes it off */
#define SFX_3_PLUS_FIRST    3                    /* sfx_3_plus(n) plays entry n + 3 */
void sfx_00(uint8_t *image);                                                           /* $255DC */
void sfx_08(uint8_t *image);                                                           /* $25606 */
void sfx_07(uint8_t *image);                                                           /* $25632 */
void sfx_10(uint8_t *image);                                                           /* $25662 */
void sfx_02(uint8_t *image);                                                           /* $2568E */
void sfx_04(uint8_t *image);                                                           /* $256BA */
void sfx_04_b(uint8_t *image);                                                         /* $256E6 */
void sfx_09(uint8_t *image);                                                           /* $25712 */
void sfx_09_b(uint8_t *image);                                                         /* $25744 */
void sfx_loop(uint8_t *image, int16_t n);                                              /* $25776 */
void sfx_11(uint8_t *image);                                                           /* $257BE */
void sfx_01(uint8_t *image);                                                           /* $257F2 */
void sfx_3_plus(uint8_t *image, int16_t n);                                            /* $2581E */
void sfx_12(uint8_t *image);                                                           /* $25866 */
void sfx_12_b(uint8_t *image);                                                         /* $25896 */
void sfx_12_short(uint8_t *image);                                                     /* $258C6 */
void sfx_12_short_b(uint8_t *image);                                                   /* $258F8 */
void sfx_13(uint8_t *image);                                                           /* $2592A */

#define SAMPLE_YM_TABLE     FMP_ADDR(0x24c62u)   /* per sample byte: three YM2149 (register, value) pairs, then a pad word */
#define SAMPLE_YM_ENTRY     8
#define SAMPLE_YM_PAIRS     3
void sample_irq_once(uint8_t *image);                                                  /* $24B02 (IRQ) */
void sample_irq_repeat(uint8_t *image);                                                /* $24B5A (IRQ) */
void music_irq(uint8_t *image);                                                        /* $24BD6 (IRQ) */

#endif
