/* The sound module (src/sound.c): the sample player, its Timer A interrupts, the music and the effects. Native
 * (batch 133): its state is defined in sound.c, pinned (include/fmp_at.h), some of it in the original's TEXT. The
 * words the Timer A interrupt shares with the main program are volatile: the original stores them in a set order. */
#ifndef FMP_SOUND_H
#define FMP_SOUND_H

#include <stdint.h>

#include "fmp.h"
#include "world_state.h"

extern const uint8_t *volatile sample_read_ptr;  /* $255A8, in TEXT: the sample IRQ's read pointer */
extern const uint8_t *volatile sample_end_ptr;   /* $255A4, in TEXT: where the IRQ stops */
extern const uint8_t *volatile sample_start;     /* $2BB12: the current sample's start */
extern const uint8_t *sample_end;                /* $2BB0E: ...and end */
extern volatile uint16_t sample_repeats;         /* $2BB1C: passes left; SAMPLE_LOOPING plays until stopped */
extern volatile uint16_t sample_playing;         /* $2AB8A: the IRQ clears it at the end */
#define SAMPLE_LOOPING      0xff
extern volatile uint8_t music_mode;              /* $2BABA: 0 off, MUSIC_LOOPING, else one pass; stop_music clears it */
#define MUSIC_LOOPING       1                    /* music_mode's mode that goes back to the first step (start_music's) */

/* a busy-wait on SAMPLE_PLAYING (the sample IRQ clears it) at the original's wait `site`: until it reads 0; 0 when
 * the kit's wait cap ran out (the case is void: test_splice's run). On the ST the IRQ clears it. */
int sample_waited_out(uint32_t site);
void stop_sample(void);                                                                /* $24A24 */
void rewind_sample(void);                                                              /* $24A0E */
void stop_looping_sample(void);                                                        /* $249F2 */
extern uint8_t *music_block;                     /* $2BB48: the loaded music (musique.pak), Malloc'd */
#define MUSIC_ORDER_BYTES   48                   /* music_order: 47 steps, then MUSIC_ORDER_END */
#define MUSIC_ORDER_END     0xff
extern const uint8_t music_order[MUSIC_ORDER_BYTES];   /* $2A126: the musique.pak entry each step plays */
/* a step of the music: its sample, the sample's length in bytes, Timer A's rate; a 0 sample ends the sequence. Ten
 * bytes on the 68000 (longs are word-aligned), as the original lays them out */
struct music_step {
    const uint8_t *sample;
    uint32_t length;
    uint16_t rate;
};
#define MUSIC_STEP_SLOTS    48                   /* music_steps: the 47 steps and the closing 0 */
extern struct music_step music_steps[MUSIC_STEP_SLOTS];   /* $29F46: lengths and rates given, samples load_music's */
#define MUSIC_ENTRIES       12                   /* load_music's room for musique.pak's entry pointers */
#define SOUND_ENTRIES       14                   /* sonful.pak's entries: the effects 0..13 */
extern uint8_t *sound_samples[SOUND_ENTRIES];    /* $2B214: sonful.pak's entry pointers, written in place */
extern uint8_t *sounds_block;                    /* $2B210: sonful.pak's block */
void load_sounds(void);                                                                /* $255B8 */
void load_music(void);                                                                 /* $26012 */
void unload_music(void);                                                               /* $26088 */
#define UNLOAD_MUSIC_WAIT_PC 0x26090u            /* its wait for the current sample's end (sample_playing) */
void stop_music(void);                                                                 /* $26000 */
void sfx_none(void);                                                                   /* $257EA */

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
/* save_mfp_state's bytes (mfp_saved, $255B0 in TEXT), one per register, in this order */
enum { MFP_SAVED_IERA, MFP_SAVED_IERB, MFP_SAVED_IMRA, MFP_SAVED_IMRB, MFP_SAVED_TADR, MFP_SAVED_TACR, MFP_SAVED_VR,
       MFP_SAVED_REGS };
extern uint8_t mfp_saved[MFP_SAVED_REGS];        /* $255B0 */
#define YM_TONE_FIRST       0                    /* the YM2149's tone periods, registers 0-5 */
#define YM_TONE_LAST        5
#define YM_MIXER            7
#define YM_MIXER_ALL_OFF    0xff
#define YM_VOLUME_A         8
#define YM_VOLUME_C         10
void enable_timer_a(void);                                                             /* $254A4 */
void ym_silence_all(void);                                                             /* $254BE */
void restore_mfp_state(void);                                                          /* $2552A */
void save_mfp_state(void);                                                             /* $25560 */
#define MFP_TIMER_STOP      0                    /* TACR values: stopped, then delay mode with /4 or /16 */
#define MFP_TIMER_DIV_4     1
#define MFP_TIMER_DIV_16    3
#define TIMER_A_SLOW_RATE   0xff                 /* set_timer_a_rate: from here on the /16 branch */
#define TIMER_A_SLOW_SHIFT  2                    /* ...whose data byte is the rate shifted left twice */
#define MFP_CLOCK_HZ        2457600u             /* the MFP timers' input clock */
#define MFP_PRESCALE_4      4                    /* MFP_TIMER_DIV_4's divisor */
#define MFP_PRESCALE_16     16                   /* MFP_TIMER_DIV_16's */
#define MFP_DATA_ZERO_COUNT 256                  /* a timer's data byte 0 counts 256 */
uint32_t timer_a_period(uint16_t rate);          /* set_timer_a_rate's word as MFP clocks a tick (release build) */
uint32_t timer_a_hz(uint16_t rate);              /* ...and as Hz (the release build's DMA sound) */
#ifndef FMP_PINNED
uint32_t sample_clocks_left(void);               /* the playing sample's time left, MFP clocks; 0 none or looping */
#endif
#define TIMER_A_VECTOR      0x134u               /* the MFP Timer A interrupt's vector (LOW_MEMORY) */
void set_timer_a_rate(uint32_t rate);                                                  /* $25470 (glue) */
void set_timer_a_vector(uint32_t handler);                                             /* $25462 (glue) */
extern volatile uint16_t sample_rate;            /* $2BB18: Timer A's rate (set_timer_a_rate) */
extern uint16_t sample_mode;                     /* $2BB1A: play_sample's mode; nonzero = sample_irq_repeat */
extern const struct music_step *volatile music_sequence;   /* $2BAB6: the music's first step */
extern const struct music_step *volatile music_seq_ptr;   /* $255AC, in TEXT: the step music_irq plays next */
/* the stubs FMP_ENTRY names in the release build (include/addrs.h) */
FMP_ENTRY_DECLARE(timer_a_idle_irq);
FMP_ENTRY_DECLARE(sample_irq_once);
FMP_ENTRY_DECLARE(sample_irq_repeat);
FMP_ENTRY_DECLARE(music_irq);
FMP_ENTRY_DECLARE(start_sample_sv);
FMP_ENTRY_DECLARE(start_music_sv);
#define TIMER_A_IDLE_IRQ    FMP_ENTRY(0x24b00u, timer_a_idle_irq)   /* the sample player's Timer A handlers' entries: a bare rte, */
#define SAMPLE_IRQ_ONCE     FMP_ENTRY(0x24b02u, sample_irq_once)   /* ...one pass, */
#define SAMPLE_IRQ_REPEAT   FMP_ENTRY(0x24b5au, sample_irq_repeat)   /* ...sample_repeats passes, */
#define MUSIC_IRQ           FMP_ENTRY(0x24bd6u, music_irq)   /* ...the music's steps */
void start_sample_sv(void);                                                            /* $24A38 */
void start_music_sv(void);                                                             /* $24A9E */
#define START_SAMPLE_SV     FMP_ENTRY(0x24a38u, start_sample_sv)   /* the two starts' entries, for Supexec */
#define START_MUSIC_SV      FMP_ENTRY(0x24a9eu, start_music_sv)
extern volatile uint16_t sample_pitch_step;      /* $2BB1E: added to sample_rate at each repeat (when nonzero) */
extern int16_t sample_current_id;                /* $2BACE: the sfx id play_sample started last */
#define SFX_ID_STEP         1                    /* play_move_sound: the sfx id it lets finish */
extern uint16_t sample_started;                  /* $2BB16: play_sample sets it 1; nothing in the program reads it */
enum sample_wait {                               /* play_sample's wait_mode, when a sample is already playing: */
    SAMPLE_WAIT_FOR_END,                         /* ...wait for it to end */
    SAMPLE_CUT,                                  /* ...stop it, wait, start */
    SAMPLE_SKIP,                                 /* ...play nothing */
    SAMPLE_RESTART_SAME,                         /* ...the same id: rewind it in place; another: as SAMPLE_CUT */
};
void play_sample(const uint8_t *data, uint32_t length, int16_t rate, int16_t mode, int16_t repeats, int16_t wait_mode,
                 int16_t pitch_step, int16_t sfx_id);                                  /* $24918 */
void start_music(const struct music_step *sequence);                                   /* $25FDE */
extern const uint32_t sound_lengths[SOUND_ENTRIES];   /* $2966C: each sonful.pak entry's sample length */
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
void sfx_00(void);                                                                     /* $255DC */
void sfx_08(void);                                                                     /* $25606 */
void sfx_07(void);                                                                     /* $25632 */
void sfx_10(void);                                                                     /* $25662 */
void sfx_02(void);                                                                     /* $2568E */
void sfx_04(void);                                                                     /* $256BA */
void sfx_04_b(void);                                                                   /* $256E6 */
void sfx_09(void);                                                                     /* $25712 */
void sfx_09_b(void);                                                                   /* $25744 */
void sfx_loop(int16_t n);                                                              /* $25776 */
void sfx_11(void);                                                                     /* $257BE */
void sfx_01(void);                                                                     /* $257F2 */
void sfx_3_plus(int16_t n);                                                            /* $2581E */
void sfx_12(void);                                                                     /* $25866 */
void sfx_12_b(void);                                                                   /* $25896 */
void sfx_12_short(void);                                                               /* $258C6 */
void sfx_12_short_b(void);                                                             /* $258F8 */
void sfx_13(void);                                                                     /* $2592A */

#define SAMPLE_VALUES       256                  /* a sample byte's values */
#define SAMPLE_YM_ENTRY     8                    /* sample_ym_table: three YM2149 (register, value) pairs, a pad word */
#define SAMPLE_YM_PAIRS     3
extern const uint8_t sample_ym_table[SAMPLE_VALUES][SAMPLE_YM_ENTRY];   /* $24C62, in TEXT */
void sample_irq_once(void);                                                            /* $24B02 (IRQ) */
void sample_irq_repeat(void);                                                          /* $24B5A (IRQ) */
void music_irq(void);                                                                  /* $24BD6 (IRQ) */
/* the handlers' ends, which the 68000's stubs call past the tick they do themselves (src/sound.c, "THE TICK AND THE END") */
void sample_once_end(void);
void sample_repeat_end(void);
void music_step_end(void);

#endif
