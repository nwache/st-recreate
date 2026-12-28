/* The STE's DMA sound for the release build (include/ste.h): the sample player's sounds played by the DMA instead of
 * Timer A's interrupt.
 *
 * WHY. On a plain ST every sample byte is an interrupt: 15,360 a second under the music, about 366 cycles each with the
 * exception, some 70% of the machine while a sound plays (STATUS.md "The music's hiss"). The STE's DMA reads a buffer
 * by itself; the CPU only refills it, once a frame.
 *
 * HOW. The game's start routines (start_sample_sv, start_music_sv) run as on the ST -- pointers, MFP saved, Timer A
 * programmed, the handler on its vector -- and then ste_sound_started masks Timer A's interrupt, so no handler runs.
 * From the next VBL the sounds are resampled into a ring that the DMA plays in a loop, mono, at 25,033 Hz: each
 * source tick is the interrupt's own (sample_step's read and compare, the handler's *_end past the end: the same
 * pointers, repeats, pitch bends and music steps), at the rate the program set (set_timer_a_rate tells ste_timer_rate).
 * The sample bytes are signed 8-bit PCM (sample_ym_table maps them to the PSG's volumes, loudest at 0x80, silent at
 * 0x7f: the sign inverted, which the ear cannot tell), so the DMA plays them as they are.
 *
 * SWITCHING (the C and X keys, ste_key): on, a sound playing goes over to the DMA at the next VBL from where its
 * pointer is; off, the DMA stops and Timer A's interrupt is unmasked, the PSG playing on from the pointer. */
#include "ste.h"

#ifdef FMP_STE
#include "machine.h"
#include "tos.h"
#include "hw.h"
#include "sound.h"

/* the DMA sound registers (the STE's, byte-wide at odd addresses) */
#define DMA_CONTROL         ((volatile uint8_t *)0xffff8901u)   /* bit 0 plays, bit 1 loops */
#define DMA_START_HIGH      ((volatile uint8_t *)0xffff8903u)   /* ...mid 8905, low 8907 */
#define DMA_COUNTER_HIGH    ((volatile uint8_t *)0xffff8909u)   /* ...mid 890B, low 890D: the byte being played */
#define DMA_END_HIGH        ((volatile uint8_t *)0xffff890fu)   /* ...mid 8911, low 8913: the byte past the frame */
#define DMA_MODE            ((volatile uint8_t *)0xffff8921u)
#define DMA_ADDRESS_STEP    2                    /* high, mid, low two bytes apart */
#define DMA_STOP            0x00
#define DMA_PLAY_LOOP       0x03
#define DMA_MONO            0x80                 /* the mode's bit 7 ... */
#define DMA_RATE_BITS       0x03                 /* ...its bits 0-1 the rate, dma_rates' index */
#define DMA_RATE_COUNT      3                    /* the three used: 50,066 Hz would cost twice 25,033's for nothing */
static const uint16_t dma_rates[DMA_RATE_COUNT] = {6258, 12517, 25033};

/* the LMC1992 volume / mixer chip both voices leave the STE through, set over the MicroWire (docs/sound.md, "The STE's
 * mixer"): TOS leaves it as the last program did, so the DMA voice could be silent or the PSG cut off */
#define MICROWIRE_DATA      ((volatile uint16_t *)0xffff8922u)
#define MICROWIRE_MASK      ((volatile uint16_t *)0xffff8924u)
#define MICROWIRE_ALL_BITS  0x07ff               /* the word's 11 bits */
#define MICROWIRE_WAIT      1000                 /* polls before giving up: a MicroWire that never completes must not hang */
#define LMC1992             (2u << 9)            /* the device address, bits 10-9 */
#define LMC_COMMAND_SHIFT   6                    /* bits 8-6 the command, 5-0 its value */
enum lmc_command { LMC_MIXER, LMC_BASS, LMC_TREBLE, LMC_MASTER, LMC_RIGHT, LMC_LEFT };
#define LMC_MIXER_BOTH      1                    /* the one value that lets the PSG through beside the DMA voice */
#define LMC_TONE_FLAT       6
#define LMC_MASTER_FULL     40
#define LMC_SIDE_FULL       20
static const uint8_t lmc_settings[][2] = {
    {LMC_MIXER, LMC_MIXER_BOTH}, {LMC_BASS, LMC_TONE_FLAT}, {LMC_TREBLE, LMC_TONE_FLAT},
    {LMC_MASTER, LMC_MASTER_FULL}, {LMC_RIGHT, LMC_SIDE_FULL}, {LMC_LEFT, LMC_SIDE_FULL},
};

/* the ring: about 160 ms at 25 kHz; the VBL keeps three frames queued (AHEAD_FRAMES x the rate / 50) */
#define RING_BYTES          4096
#define AHEAD_FRAMES        3
#define FRAMES_PER_SECOND   50
#define FRAC_ONE            (1u << 16)           /* the source position's fraction, 16.16 */
#define SILENT              0
#define DRAIN_FRAMES        8                    /* VBLs of silence queued before the DMA stops */
#define CUT_AHEAD           64                   /* a cut-in sound starts this far past the byte playing (the DMA reads
                                                  * a few bytes ahead) */

static int8_t *ring;                             /* RING_BYTES (ste_sound_alloc), before ste_present shows the feature */
static uint16_t write_at;                        /* the next byte the fill writes */
static uint32_t frac, step;                      /* the source position's fraction; the source per output byte */
static uint16_t output_rate = 25033;             /* the DMA's rate for the sound playing (begin_sound) */
static uint8_t output_mode;
static uint8_t finished;                         /* the ring's last sound ended: only its tail and silence are queued */
static int8_t current;                           /* the byte the last tick put out */
static uint8_t running, drain, was_on;
static volatile uint8_t pending;                 /* a sound started: the next VBL starts the DMA */
static volatile uint16_t timer_rate;             /* set_timer_a_rate's last word */

static void dma_address(volatile uint8_t *high, const void *at)
{
    uint32_t address = (uint32_t)(uintptr_t)at;
    high[0] = (uint8_t)(address >> 16);
    high[DMA_ADDRESS_STEP] = (uint8_t)(address >> 8);
    high[2 * DMA_ADDRESS_STEP] = (uint8_t)address;
}

/* at start-up on a machine with DMA sound: the ring, 0 when there is no memory for it (the PSG plays then) */
int ste_sound_alloc(void)
{
    ring = (int8_t *)ste_buffer(RING_BYTES);
    return ring != 0;
}

/* the ring's byte the DMA plays now */
static uint16_t playing_at(void)
{
    uint32_t address = (uint32_t)DMA_COUNTER_HIGH[0] << 16 | (uint32_t)DMA_COUNTER_HIGH[DMA_ADDRESS_STEP] << 8
                       | DMA_COUNTER_HIGH[2 * DMA_ADDRESS_STEP];
    return (uint16_t)((address - (uint32_t)(uintptr_t)ring) & (RING_BYTES - 1));
}

/* the source per output byte, 16.16 */
static uint32_t step_for(uint16_t rate)
{
    uint32_t hz = timer_a_hz(rate);
    return (hz / output_rate << 16) + ((hz % output_rate) << 16) / output_rate;   /* exact, in 32 bits */
}

/* the DMA mode for a sound at `rate`: the lowest DMA rate at or above it (a sound from 6,258 Hz up costs the CPU what
 * its own rate needs; a later step faster than it is resampled down) */
static uint8_t mode_for(uint16_t rate)
{
    uint32_t hz = timer_a_hz(rate);
    uint8_t index = 0;
    while (index < DMA_RATE_COUNT - 1 && dma_rates[index] < hz)
        index++;
    return (uint8_t)(DMA_MONO | index);
}

/* the handler on Timer A's vector: which end a tick past the sample's end calls, or none (idle: nothing plays) */
static void (*end_for_vector(void))(void)
{
    uint32_t handler = be32(LOW_MEMORY + TIMER_A_VECTOR);
    if (handler == SAMPLE_IRQ_ONCE)
        return sample_once_end;
    if (handler == SAMPLE_IRQ_REPEAT)
        return sample_repeat_end;
    if (handler == MUSIC_IRQ)
        return music_step_end;
    return 0;
}

/* past the sample's end: the handler's end with the pointer past it, as the interrupt's tick; the end function's
 * pointers, rate and handler (the idle one when it finished the sound: 0) read back */
static void (*tick_past_end(const uint8_t *at, void (*end)(void)))(void)
{
    sample_read_ptr = at + 1;
    end();
    return end_for_vector();
}

/* the 68000's loop for `count` (1..RING_BYTES) bytes from `to`, with a step below one source byte: each output the
 * current byte, then the fraction stepped, and on its carry the interrupt's tick (the next byte, or -- at the end --
 * back to C). Returns the bytes written; *ended when the last of them owes the end's tick. */
static uint16_t run_68k(uint16_t to, uint16_t count, const uint8_t **at, const uint8_t *last, uint16_t *fraction,
                        uint16_t per_byte, int8_t *byte, int *ended)
{
    int8_t *out = ring + to;
    const uint8_t *from = *at;
    uint16_t left = (uint16_t)(count - 1), position = *fraction;
    int8_t now = *byte;
    int16_t hit;
    __asm__ volatile(
        "1:\tmove.b %[now],(%[out])+\n\t"
        "add.w %[step],%[pos]\n\t"
        "bcc.s 2f\n\t"                          /* no source byte due */
        "cmpa.l %[last],%[from]\n\t"
        "bge.s 3f\n\t"                          /* at + 1 > end (signed, as cmpa.l): the end's tick */
        "move.b (%[from])+,%[now]\n"
        "2:\tdbf %[left],1b\n\t"
        "moveq #0,%[hit]\n\t"
        "bra.s 4f\n"
        "3:\tmoveq #1,%[hit]\n"
        "4:"
        : [out] "+a"(out), [from] "+a"(from), [left] "+d"(left), [pos] "+d"(position), [now] "+d"(now), [hit] "=d"(hit)
        : [last] "a"(last), [step] "d"(per_byte)
        : "cc", "memory");
    *at = from;
    *fraction = position;
    *byte = now;
    *ended = hit;
    return hit ? (uint16_t)(count - left) : count;
}

/* `count` bytes into the ring from write_at: the sound resampled while one plays, silence after. Each source tick is
 * the interrupt's (sample_step: the byte at the read pointer out, the pointer past it; past the end, not out but the
 * handler's end), the pointers kept in registers between two ends and stored back before each. The ring is written in
 * at most two runs (to its end, then from its start). */
static void fill(uint16_t count)
{
    void (*end)(void) = end_for_vector();
    const uint8_t *at = sample_read_ptr;
    uint32_t position = frac;
    int8_t byte = current;
    uint16_t to = write_at;
    while (count) {
        uint16_t run = (uint16_t)(RING_BYTES - to) < count ? (uint16_t)(RING_BYTES - to) : count, written = run;
        if (!end) {
            for (uint16_t n = 0; n < run; n++)
                ring[to + n] = SILENT;
        } else if (step < FRAC_ONE) {
            uint16_t fraction = (uint16_t)position;
            int ended;
            written = run_68k(to, run, &at, sample_end_ptr, &fraction, (uint16_t)step, &byte, &ended);
            position = fraction;
            if (ended && !(end = tick_past_end(at, end)))
                byte = SILENT;
            if (ended)
                at = sample_read_ptr;
        } else {                                 /* a source at or above the output rate: a byte or more an output */
            for (uint16_t n = 0; n < run; n++) {
                ring[to + n] = byte;
                for (position += step; end && position >= FRAC_ONE; position -= FRAC_ONE) {
                    if ((int32_t)(uintptr_t)at < (int32_t)(uintptr_t)sample_end_ptr) {
                        byte = (int8_t)*at++;
                        continue;
                    }
                    if (!(end = tick_past_end(at, end)))
                        byte = SILENT;
                    at = sample_read_ptr;
                }
            }
        }
        to = (uint16_t)((to + written) & (RING_BYTES - 1));
        count = (uint16_t)(count - written);
    }
    sample_read_ptr = at;
    frac = position;
    current = byte;
    write_at = to;
    if (!end)
        finished = 1;
}

/* three frames of the output rate */
static uint16_t ahead_bytes(void)
{
    return (uint16_t)(output_rate * AHEAD_FRAMES / FRAMES_PER_SECOND);
}

static void dma_stop(void)
{
    *DMA_CONTROL = DMA_STOP;
    running = 0;
}

/* a sound started: three frames of it queued. At the rate the DMA already plays, after the last sound's tail when that
 * one ended (nothing of it lost, as on the ST), or cutting in just past the byte playing when it was still going (as
 * the ST's cut); at another rate the ring from its start, the DMA restarted at the new one. From silence each time. */
static void begin_sound(void)
{
    uint8_t mode = mode_for(timer_rate);
    int follow = running && mode == output_mode;
    if (follow && !finished)
        write_at = (uint16_t)((playing_at() + CUT_AHEAD) & (RING_BYTES - 1));
    if (!follow) {
        *DMA_CONTROL = DMA_STOP;
        write_at = 0;
        output_mode = mode;
        output_rate = dma_rates[mode & DMA_RATE_BITS];
    }
    frac = 0;
    current = SILENT;
    finished = 0;
    step = step_for(timer_rate);
    fill(ahead_bytes());
    if (!follow) {
        dma_address(DMA_START_HIGH, ring);
        dma_address(DMA_END_HIGH, ring + RING_BYTES);
        *DMA_MODE = output_mode;
        *DMA_CONTROL = DMA_PLAY_LOOP;
        running = 1;
    }
    drain = DRAIN_FRAMES;
}

/* (supervisor) the DMA silent for good: the program ends (src/desktop.c) */
void ste_sound_stop_sv(void)
{
    if (ste_present & STE_DMA_SOUND)
        dma_stop();
}

/* Timer A's interrupt masked (the DMA plays) or unmasked (the PSG does) */
static void timer_a_masked(int masked)
{
    if (masked)
        hw_bclr8(MFP_IMRA, MFP_TIMER_A_BIT);
    else
        hw_bset8(MFP_IMRA, MFP_TIMER_A_BIT);
}

/* one LMC1992 command: the mask, then the word; the MicroWire done when the mask reads back as itself (it rotates while
 * the word shifts out), or after MICROWIRE_WAIT polls */
static void lmc_write(uint8_t command, uint8_t value)
{
    *MICROWIRE_MASK = MICROWIRE_ALL_BITS;
    *MICROWIRE_DATA = (uint16_t)(LMC1992 | (uint16_t)command << LMC_COMMAND_SHIFT | value);
    for (int poll = 0; poll < MICROWIRE_WAIT && *MICROWIRE_MASK != MICROWIRE_ALL_BITS; poll++)
        ;
}

/* (supervisor, at start-up on a machine with DMA sound) both voices through, at full volume, the tone flat */
int32_t ste_sound_init_sv(void)
{
    for (unsigned n = 0; n < sizeof lmc_settings / sizeof lmc_settings[0]; n++)
        lmc_write(lmc_settings[n][0], lmc_settings[n][1]);
    return 0;
}

/* (supervisor, interrupts masked: start_timer_a's tail) a sound started; with the DMA on, its interrupt masked and
 * the DMA started at the next VBL */
void ste_sound_started(void)
{
    if (!STE_USING(STE_DMA_SOUND))
        return;
    timer_a_masked(1);
    pending = 1;
}

/* (supervisor: set_timer_a_rate) the rate the program set, which the resampler follows */
void ste_timer_rate(uint16_t rate)
{
    timer_rate = rate;
    if (STE_USING(STE_DMA_SOUND))                /* only then: on a plain ST this runs in the sample interrupt */
        step = step_for(rate);
}

/* (VBL) the switch followed, a started sound handed to the DMA, the ring kept three frames ahead */
void ste_sound_vbl(void)
{
    uint8_t on = STE_USING(STE_DMA_SOUND) != 0;
    int playing = end_for_vector() != 0;
    if (on != was_on) {
        was_on = on;
        if (on) {
            if (playing) {                       /* over to the DMA from where the pointer is */
                timer_a_masked(1);
                pending = 1;
            }
        } else {
            pending = 0;
            if (running)
                dma_stop();
            if (playing)
                timer_a_masked(0);              /* the PSG plays on */
            return;
        }
    }
    if (!on)
        return;
    if (pending) {
        pending = 0;
        if (playing)
            begin_sound();
        return;
    }
    if (!running)
        return;
    uint16_t played = playing_at(), queued = (uint16_t)((write_at - played) & (RING_BYTES - 1)), ahead = ahead_bytes();
    if (queued > ahead) {                        /* never queued that much: the DMA overtook a late refill */
        write_at = (uint16_t)((played + CUT_AHEAD) & (RING_BYTES - 1));
        queued = CUT_AHEAD;
    }
    if (queued < ahead)
        fill((uint16_t)(ahead - queued));
    if (!playing && !--drain)
        dma_stop();
}
#endif
