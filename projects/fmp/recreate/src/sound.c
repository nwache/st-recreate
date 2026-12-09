/* sound module helpers, verified against the original by test/test_catalog.py (gen_batch4.py). */
#include "machine.h"
#include "sound.h"
#include "tos.h"
#include "frame.h"
#include "screen.h"
#include "hw.h"
#include "psg.h"
#include "sched.h"

/* $257EA: a silenced effect */
void sfx_none(uint8_t *image)
{
    (void)image;
}

/* $24A24 (asm): the sample ends at the IRQ's next pass: one repeat left, read pointer at the end. On the ST the
 * IRQ reads these between any two stores; the original stores them in this order. */
void stop_sample(uint8_t *image)
{
    wr16(image + SAMPLE_REPEATS, 1);
    wr32(image + SAMPLE_READ_PTR, be32(image + SAMPLE_END_PTR));
}

/* $24A0E (asm): the IRQ restarts the current sample: read pointer at its start, end pointer at its end */
void rewind_sample(uint8_t *image)
{
    wr32(image + SAMPLE_READ_PTR, be32(image + SAMPLE_START));
    wr32(image + SAMPLE_END_PTR, be32(image + SAMPLE_END));
}

/* $249F2: a looping sample (SAMPLE_LOOPING repeats) that is playing ends at its next pass */
void stop_looping_sample(uint8_t *image)
{
    if (be16(image + SAMPLE_PLAYING) && be16(image + SAMPLE_REPEATS) == SAMPLE_LOOPING)
        stop_sample(image);
}

/* $26000: the music flag cleared and the sample (the music's) stopped */
void stop_music(uint8_t *image)
{
    image[MUSIC_ON] = 0;
    stop_sample(image);
}

/* $26088: the music stopped, the current sample left to end (SAMPLE_PLAYING, which the Timer A interrupt clears,
 * waited for at the original's re-read of it), then its block freed; nothing freed when the kit's cap ends the wait
 * (the case is void) */
void unload_music(uint8_t *image)
{
    stop_music(image);
    if (!sample_waited_out(image, UNLOAD_MUSIC_WAIT_PC))
        return;
    gemdos_mfree(image, be32(image + MUSIC_BLOCK));
}

/* $26012: musique.pak into MUSIC_BLOCK, then MUSIC_STEPS built from MUSIC_ORDER: each step's sample pointer
 * is its entry's, and a 0 pointer closes the sequence */
void load_music(uint8_t *image)
{
    FRAME_ARRAY(entries, MUSIC_ENTRIES_BYTES);
    wr32(image + MUSIC_BLOCK, load_pak_resource_at(image, MUSIC_NAME, entries));
    uint32_t step = MUSIC_STEPS;
    for (int16_t order = 0; image[MUSIC_ORDER + (uint32_t)(int32_t)order] != MUSIC_ORDER_END; order++, step += MUSIC_STEP_BYTES)
        wr32(image + step, be32(image + (entries + (uint32_t)((int32_t)image[MUSIC_ORDER + (uint32_t)(int32_t)order] * 4))));
    wr32(image + step, 0);
}

/* $255B8: sonful.pak, its entry pointers straight into SOUND_SAMPLES */
void load_sounds(uint8_t *image)
{
    wr32(image + SOUNDS_BLOCK, load_pak_resource_at(image, SOUNDS_NAME, SOUND_SAMPLES));
}

/* $254A4 (supervisor): Timer A's interrupt unmasked and enabled (bit 5 of IMRA and IERA), the MFP's end of
 * interrupt automatic (VR bit 3 cleared) */
void enable_timer_a(uint8_t *image)
{
    (void)image;
    hw_bset8(MFP_IMRA, MFP_TIMER_A_BIT);         /* the original's ori.b #$20: the same read-modify-write */
    hw_bset8(MFP_IERA, MFP_TIMER_A_BIT);
    hw_bclr8(MFP_VR, MFP_VR_SOFTWARE_EOI_BIT);
}

/* $254BE (supervisor): every tone period (registers 0-5) and volume (8-10) 0 and the mixer (7) all off */
void ym_silence_all(uint8_t *image)
{
    (void)image;
    for (unsigned reg = YM_TONE_FIRST; reg <= YM_TONE_LAST; reg++)
        psg_port_write(reg, 0);
    psg_port_write(YM_MIXER, YM_MIXER_ALL_OFF);
    for (unsigned reg = YM_VOLUME_A; reg <= YM_VOLUME_C; reg++)
        psg_port_write(reg, 0);
}

/* the MFP registers save_mfp_state keeps, in the order restore_mfp_state puts them back, and each one's byte
 * (FMP_ADDR addresses: image offsets on the host, absolute on target, where image is 0) */
static const struct { uint32_t reg, saved; } mfp_saved[] = {
    {MFP_VR, MFP_SAVED_VR}, {MFP_TACR, MFP_SAVED_TACR}, {MFP_TADR, MFP_SAVED_TADR}, {MFP_IMRB, MFP_SAVED_IMRB},
    {MFP_IMRA, MFP_SAVED_IMRA}, {MFP_IERB, MFP_SAVED_IERB}, {MFP_IERA, MFP_SAVED_IERA},
};

/* the MFP registers save_mfp_state reads, in its order, and the TEXT byte each goes to */
static const struct { uint32_t reg, saved; } mfp_reads[] = {
    {MFP_IERA, MFP_SAVED_IERA}, {MFP_IERB, MFP_SAVED_IERB}, {MFP_IMRA, MFP_SAVED_IMRA}, {MFP_IMRB, MFP_SAVED_IMRB},
    {MFP_TADR, MFP_SAVED_TADR}, {MFP_TACR, MFP_SAVED_TACR}, {MFP_VR, MFP_SAVED_VR},
};

/* $25560 (supervisor): the seven MFP registers the sample player takes over, read into TEXT for
 * restore_mfp_state -- TADR read is Timer A's live count, which restore_mfp_state then writes back as the reload */
void save_mfp_state(uint8_t *image)
{
    for (unsigned n = 0; n < sizeof mfp_reads / sizeof mfp_reads[0]; n++)
        image[mfp_reads[n].saved] = hw_read8(mfp_reads[n].reg);
}

/* $2552A (supervisor): the seven MFP registers save_mfp_state kept (in TEXT, from MFP_SAVED_IERA) put back */
void restore_mfp_state(uint8_t *image)
{
    for (unsigned n = 0; n < sizeof mfp_saved / sizeof mfp_saved[0]; n++)
        hw_write8(mfp_saved[n].reg, image[mfp_saved[n].saved]);
}

/* $25470 (supervisor; glue: d0 the rate): Timer A stopped, then its data the rate and its control /4 -- or, from
 * TIMER_A_SLOW_RATE on (a signed word compare), the rate shifted left twice (its low byte) and /16 */
void set_timer_a_rate(uint8_t *image, uint32_t rate)
{
    (void)image;
    int16_t word = (int16_t)rate;
    hw_write8(MFP_TACR, MFP_TIMER_STOP);
    if (word < TIMER_A_SLOW_RATE) {
        hw_write8(MFP_TADR, (uint8_t)word);
        hw_write8(MFP_TACR, MFP_TIMER_DIV_4);
    } else {
        hw_write8(MFP_TADR, (uint8_t)((uint16_t)word << 2));
        hw_write8(MFP_TACR, MFP_TIMER_DIV_16);
    }
}

/* $25462 (supervisor; glue: a0 the handler): the Timer A vector set, interrupts masked meanwhile (the caller's SR
 * is d0 back, which no C caller reads) */
void set_timer_a_vector(uint8_t *image, uint32_t handler)
{
    wr32(image + TIMER_A_VECTOR, handler);
}

/* the caller's SR kept and interrupts masked (IPL 7) while the sample player rewires Timer A; host: nothing */
static uint16_t mask_interrupts_saving_sr(void)
{
    uint16_t sr = 0;
#ifdef FMP_TARGET
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) :: "cc", "memory");
#endif
    return sr;
}

static void restore_interrupts(uint16_t sr)
{
#ifdef FMP_TARGET
    __asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "cc", "memory");
#else
    (void)sr;
#endif
}

/* the two starts' common tail: Timer A enabled, the YM silenced, `handler` on the vector, SAMPLE_PLAYING set */
static void start_timer_a(uint8_t *image, uint32_t handler)
{
    enable_timer_a(image);
    ym_silence_all(image);
    set_timer_a_vector(image, handler);
    wr16(image + SAMPLE_PLAYING, 1);
}

/* $24A38 (supervisor, by play_sample's Supexec): the current sample from its start, the MFP state saved, Timer A
 * at SAMPLE_RATE on the one-pass or the repeating handler (SAMPLE_MODE) */
void start_sample_sv(uint8_t *image)
{
    uint16_t sr = mask_interrupts_saving_sr();
    wr32(image + SAMPLE_READ_PTR, be32(image + SAMPLE_START));
    wr32(image + SAMPLE_END_PTR, be32(image + SAMPLE_END));
    save_mfp_state(image);
    set_timer_a_vector(image, TIMER_A_IDLE_IRQ);
    set_timer_a_rate(image, be16(image + SAMPLE_RATE));
    start_timer_a(image, be16(image + SAMPLE_MODE) ? SAMPLE_IRQ_REPEAT : SAMPLE_IRQ_ONCE);
    restore_interrupts(sr);
}

/* $24A9E (supervisor): the music from MUSIC_SEQUENCE's first step -- its sample pointer, length and rate word --
 * with MUSIC_SEQ_PTR left on the next step, on music_irq */
void start_music_sv(uint8_t *image)
{
    uint16_t sr = mask_interrupts_saving_sr();
    set_timer_a_vector(image, TIMER_A_IDLE_IRQ);
    save_mfp_state(image);
    uint32_t step = be32(image + MUSIC_SEQUENCE);
    wr32(image + MUSIC_SEQ_PTR, step);
    uint32_t start = be32(image + step);
    wr32(image + SAMPLE_READ_PTR, start);
    wr32(image + SAMPLE_END_PTR, start + be32(image + step + MUSIC_STEP_LENGTH));
    set_timer_a_rate(image, be16(image + step + MUSIC_STEP_RATE));
    wr32(image + MUSIC_SEQ_PTR, step + MUSIC_STEP_BYTES);
    start_timer_a(image, MUSIC_IRQ);
    restore_interrupts(sr);
}

/* play_sample's busy-waits on SAMPLE_PLAYING (a word the sample IRQ clears): the original's re-read of it */
#define WAIT_FOR_END_PC     0x24948u
#define CUT_WAIT_PC         0x2495eu
#define RESTART_CUT_WAIT_PC 0x249aau

/* until SAMPLE_PLAYING reads 0 at the wait at `site`; 0 when the model's cap ran out (the case is void) */
int sample_waited_out(uint8_t *image, uint32_t site)
{
    uint16_t playing;
    do {
        if (!sched_poll16(image, SAMPLE_PLAYING, site, &playing))
            return 0;
    } while (playing);
    return 1;
}

/* the playing sample stopped at the IRQ's next pass, then waited out; a sample not playing passes straight on */
static int cut_sample(uint8_t *image, uint32_t site)
{
    if (!be16(image + SAMPLE_PLAYING))
        return 1;
    stop_sample(image);
    return sample_waited_out(image, site);
}

/* the sample's id and passes, as both of play_sample's starts (the rewind in place and the Supexec) store them */
static void note_sample(uint8_t *image, int16_t sfx_id, int16_t repeats)
{
    wr16(image + SAMPLE_CURRENT_ID, (uint16_t)sfx_id);
    wr16(image + SAMPLE_STARTED, 1);
    wr16(image + SAMPLE_REPEATS, (uint16_t)repeats);
}

/* $24918: `length` bytes from `data` at `rate` through Timer A (start_sample_sv, by Supexec); `mode` nonzero repeats
 * it `repeats` times (SAMPLE_LOOPING: until stopped), the rate bent by `pitch_step` at each. The sample's fields
 * are stored first, whatever `wait_mode` (enum sample_wait; any other value starts at once) then does with one
 * already playing. */
void play_sample(uint8_t *image, uint32_t data, uint32_t length, int16_t rate, int16_t mode, int16_t repeats,
                 int16_t wait_mode, int16_t pitch_step, int16_t sfx_id)
{
    wr16(image + SAMPLE_RATE, (uint16_t)rate);
    wr16(image + SAMPLE_MODE, (uint16_t)mode);
    wr32(image + SAMPLE_START, data);
    wr32(image + SAMPLE_END, data + length);
    wr16(image + SAMPLE_PITCH_STEP, (uint16_t)pitch_step);
    switch (wait_mode) {
    case SAMPLE_WAIT_FOR_END:
        if (!sample_waited_out(image, WAIT_FOR_END_PC))
            return;
        break;
    case SAMPLE_CUT:
        if (!cut_sample(image, CUT_WAIT_PC))
            return;
        break;
    case SAMPLE_SKIP:
        if (be16(image + SAMPLE_PLAYING))
            return;
        break;
    case SAMPLE_RESTART_SAME:
        if (be16(image + SAMPLE_PLAYING) && (int16_t)be16(image + SAMPLE_CURRENT_ID) == sfx_id) {
            note_sample(image, sfx_id, repeats);
            rewind_sample(image);
            return;
        }
        if (!cut_sample(image, RESTART_CUT_WAIT_PC))
            return;
        break;
    }
    note_sample(image, sfx_id, repeats);
    SUPEXEC(image, START_SAMPLE_SV, start_sample_sv);
}

/* $25FDE: the music from `sequence` (MUSIC_STEPS' layout), MUSIC_ON set, started by Supexec (start_music_sv) */
void start_music(uint8_t *image, uint32_t sequence)
{
    wr32(image + MUSIC_SEQUENCE, sequence);
    image[MUSIC_ON] = 1;
    SUPEXEC(image, START_MUSIC_SV, start_music_sv);
}

/* ---- the sound effects: sonful.pak entry `id` (SOUND_SAMPLES, SOUND_LENGTHS) by play_sample, cutting whatever
 * plays, the entry number its sfx id ---- */

static uint32_t sound_entry(uint8_t *image, uint32_t table, int16_t id)
{
    return be32(image + (table + (uint32_t)((int32_t)id * SOUND_ENTRY_BYTES)));
}

/* `length` bytes of entry `id`; `mode` nonzero repeats it `repeats` times, the rate bent by `pitch_step` at each */
static void play_effect_head(uint8_t *image, int16_t id, uint32_t length, int16_t rate, int16_t mode, int16_t repeats,
                             int16_t pitch_step)
{
    play_sample(image, sound_entry(image, SOUND_SAMPLES, id), length, rate, mode, repeats, SAMPLE_CUT, pitch_step, id);
}

/* ...the whole entry */
static void play_effect(uint8_t *image, int16_t id, int16_t rate, int16_t mode, int16_t repeats, int16_t pitch_step)
{
    play_effect_head(image, id, sound_entry(image, SOUND_LENGTHS, id), rate, mode, repeats, pitch_step);
}

/* ...once, without a bend */
static void play_effect_once(uint8_t *image, int16_t id, int16_t rate)
{
    play_effect(image, id, rate, SAMPLE_MODE_ONCE, 0, 0);
}

/* ...looping until stop_looping_sample */
static void play_effect_looping(uint8_t *image, int16_t id, int16_t rate)
{
    play_effect(image, id, rate, SAMPLE_MODE_REPEAT, SAMPLE_LOOPING, 0);
}

/* $255DC */
void sfx_00(uint8_t *image)
{
    play_effect_once(image, 0, SFX_RATE);
}

/* $257F2 */
void sfx_01(uint8_t *image)
{
    play_effect_once(image, 1, SFX_RATE);
}

/* $2568E */
void sfx_02(uint8_t *image)
{
    play_effect_once(image, 2, SFX_RATE);
}

/* $256BA */
void sfx_04(uint8_t *image)
{
    play_effect_once(image, 4, SFX_RATE);
}

/* $256E6: sfx_04's twin */
void sfx_04_b(uint8_t *image)
{
    play_effect_once(image, 4, SFX_RATE);
}

/* $25632 */
void sfx_07(uint8_t *image)
{
    play_effect_looping(image, 7, SFX_RATE);
}

/* $25662 */
void sfx_10(uint8_t *image)
{
    play_effect_once(image, 10, SFX_RATE);
}

/* $257BE */
void sfx_11(uint8_t *image)
{
    play_effect_once(image, 11, SFX_RATE_LOW);
}

/* $25866 */
void sfx_12(uint8_t *image)
{
    play_effect_looping(image, 12, SFX_RATE);
}

/* $25896 */
void sfx_12_b(uint8_t *image)
{
    play_effect_looping(image, 12, SFX_RATE_LOW);
}

/* $2592A */
void sfx_13(uint8_t *image)
{
    play_effect_once(image, 13, SFX_RATE);
}


/* $25606: the shot (shot_effect, $20C74), entry 8's head */
void sfx_08(uint8_t *image)
{
    play_effect_head(image, 8, SFX_08_LENGTH, SFX_RATE, SAMPLE_MODE_ONCE, 0, 0);
}

/* $25712 / $25744: entry 9 five times, its pitch rising / falling (a smaller Timer A count is a shorter period) */
void sfx_09(uint8_t *image)
{
    play_effect(image, 9, SFX_RATE_LOW, SAMPLE_MODE_REPEAT, SFX_09_REPEATS, -SFX_09_PITCH_STEP);
}

void sfx_09_b(uint8_t *image)
{
    play_effect(image, 9, SFX_RATE_09_B, SAMPLE_MODE_REPEAT, SFX_09_REPEATS, SFX_09_PITCH_STEP);
}

/* $258C6 / $258F8: entry 12's head thirty times, its pitch falling / rising */
void sfx_12_short(uint8_t *image)
{
    play_effect_head(image, 12, SFX_12_SHORT_LENGTH, SFX_RATE, SAMPLE_MODE_REPEAT, SFX_12_SHORT_REPEATS, SFX_12_SHORT_PITCH_STEP);
}

void sfx_12_short_b(uint8_t *image)
{
    play_effect_head(image, 12, SFX_12_SHORT_LENGTH, SFX_RATE_12_SHORT_B, SAMPLE_MODE_REPEAT, SFX_12_SHORT_REPEATS, -SFX_12_SHORT_PITCH_STEP);
}

/* $25776: entry `n` looping until stop_looping_sample */
void sfx_loop(uint8_t *image, int16_t n)
{
    play_effect_looping(image, n, SFX_RATE);
}

/* $2581E: entry `n` + 3 once (a word sum) */
void sfx_3_plus(uint8_t *image, int16_t n)
{
    play_effect_once(image, (int16_t)(n + SFX_3_PLUS_FIRST), SFX_RATE);
}

/* ---- the sample player's Timer A handlers (each an interrupt: entered by the IRQ, left by `rte`) ---- */

/* the three YM2149 (register, value) pairs SAMPLE_YM_TABLE holds for a sample byte -- the original's movep.l and
 * movep.w to $ff8800, which land on the select / data ports and their mirrors */
static void sample_out(uint8_t *image, uint8_t sample)
{
    uint32_t entry = SAMPLE_YM_TABLE + (uint32_t)sample * SAMPLE_YM_ENTRY;
    for (uint32_t pair = 0; pair < SAMPLE_YM_PAIRS; pair++)
        psg_port_write(image[entry + 2 * pair], image[entry + 2 * pair + 1]);
}

/* the next sample byte, the read pointer past it; 1 when that ran beyond SAMPLE_END_PTR (a signed compare, as cmpa.l) */
static int sample_step(uint8_t *image, uint8_t *sample)
{
    uint32_t at = be32(image + SAMPLE_READ_PTR);
    *sample = image[at];
    wr32(image + SAMPLE_READ_PTR, at + 1);
    return (int32_t)(at + 1) > (int32_t)be32(image + SAMPLE_END_PTR);
}

/* the sample over: the idle handler on Timer A, the MFP as it was, SAMPLE_PLAYING cleared */
static void sample_finished(uint8_t *image)
{
    set_timer_a_vector(image, TIMER_A_IDLE_IRQ);
    restore_mfp_state(image);
    wr16(image + SAMPLE_PLAYING, 0);
}

/* $24B02 (IRQ): one pass -- a sample byte out each tick until the end, then finished */
void sample_irq_once(uint8_t *image)
{
    uint8_t sample;
    if (sample_step(image, &sample))
        sample_finished(image);
    else
        sample_out(image, sample);
}

/* $24B5A (IRQ): SAMPLE_REPEATS passes (SAMPLE_LOOPING: until stopped). At each end: one pass fewer (finished at none),
 * the rate bent by SAMPLE_PITCH_STEP when nonzero, and the read pointer back at SAMPLE_START. */
void sample_irq_repeat(uint8_t *image)
{
    uint8_t sample;
    if (!sample_step(image, &sample)) {
        sample_out(image, sample);
        return;
    }
    uint16_t repeats = be16(image + SAMPLE_REPEATS);
    if (repeats != SAMPLE_LOOPING) {
        wr16(image + SAMPLE_REPEATS, --repeats);
        if (!repeats) {
            sample_finished(image);
            return;
        }
    }
    uint16_t step = be16(image + SAMPLE_PITCH_STEP);
    if (step) {
        uint16_t rate = (uint16_t)(step + be16(image + SAMPLE_RATE));
        wr16(image + SAMPLE_RATE, rate);
        set_timer_a_rate(image, rate);
    }
    wr32(image + SAMPLE_READ_PTR, be32(image + SAMPLE_START));
}

/* $24BD6 (IRQ): the music's Timer A handler -- a sample byte out each tick, as sample_irq_once; at the step's end, with
 * MUSIC_ON clear the music is over (finished, as a sample). Else the next step {sample, length, rate} at MUSIC_SEQ_PTR
 * is taken: a 0 sample pointer ends the sequence, back to its first step when MUSIC_ON is MUSIC_LOOPING (start_music's)
 * and finished otherwise. The step's sample becomes the one read, Timer A takes its rate (the low word of the
 * original's d0, all set_timer_a_rate reads), MUSIC_SEQ_PTR moves past it. */
void music_irq(uint8_t *image)
{
    uint8_t sample;
    if (!sample_step(image, &sample)) {
        sample_out(image, sample);
        return;
    }
    uint8_t mode = image[MUSIC_ON];
    if (!mode) {
        sample_finished(image);
        return;
    }
    uint32_t step = be32(image + MUSIC_SEQ_PTR);
    uint32_t data = be32(image + step);
    if (!data) {
        if (mode != MUSIC_LOOPING) {
            sample_finished(image);
            return;
        }
        step = be32(image + MUSIC_SEQUENCE);
        wr32(image + MUSIC_SEQ_PTR, step);
        data = be32(image + step);
    }
    wr32(image + SAMPLE_READ_PTR, data);
    wr32(image + SAMPLE_END_PTR, data + be32(image + step + MUSIC_STEP_LENGTH));
    uint16_t rate = be16(image + step + MUSIC_STEP_RATE);
    wr32(image + MUSIC_SEQ_PTR, step + MUSIC_STEP_BYTES);
    set_timer_a_rate(image, rate);
}
