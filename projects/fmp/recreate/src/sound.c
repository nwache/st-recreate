/* The sound module, verified against the original on the target (make test; gen_batch4.py, gen_batch14.py,
 * gen_batch31.py, gen_batch60.py and the sample player's batches). Native (batch 133): the sample player's state, the
 * music's tables, sonful.pak's pointers and lengths and the YM table are defined here, pinned (include/fmp_at.h) --
 * the read and end pointers, the next step and the saved MFP bytes in the original's TEXT, where its asm kept them. */
#include "machine.h"
#include "fmp_at.h"
#include "sound.h"
#include "tos.h"
#include "screen.h"
#include "hw.h"
#include "psg.h"
#include "sched.h"
#include "ste.h"

_Static_assert(sizeof(struct music_step) == 10, "a music step is the original's 10 bytes");

FMP_AT(0x255a4) const uint8_t *volatile sample_end_ptr;
FMP_AT(0x255a8) const uint8_t *volatile sample_read_ptr;
FMP_AT(0x255ac) const struct music_step *volatile music_seq_ptr;
FMP_AT(0x255b0) uint8_t mfp_saved[MFP_SAVED_REGS];
FMP_AT(0x2bb12) const uint8_t *volatile sample_start;
FMP_AT(0x2bb0e) const uint8_t *sample_end;
FMP_AT(0x2bb1c) volatile uint16_t sample_repeats;
FMP_AT(0x2ab8a) volatile uint16_t sample_playing;
FMP_AT(0x2baba) volatile uint8_t music_mode;
FMP_AT(0x2bb18) volatile uint16_t sample_rate;
FMP_AT(0x2bb1a) uint16_t sample_mode;
FMP_AT(0x2bab6) const struct music_step *volatile music_sequence;
FMP_AT(0x2bb1e) volatile uint16_t sample_pitch_step;
FMP_AT(0x2bace) int16_t sample_current_id;
FMP_AT(0x2bb16) uint16_t sample_started;
FMP_AT(0x2bb48) uint8_t *music_block;
FMP_AT(0x2b210) uint8_t *sounds_block;
FMP_AT(0x2b214) uint8_t *sound_samples[SOUND_ENTRIES];

/* the original's tables, their initializers FULL.PRG's bytes: the YM pairs per sample byte, sonful.pak's sample
 * lengths, the music's steps (each sample filled in by load_music) and the musique.pak entry of each step */
FMP_AT(0x24c62) const uint8_t sample_ym_table[SAMPLE_VALUES][SAMPLE_YM_ENTRY] = {
    {8, 12, 9, 11, 10, 9, 0, 0}, {8, 12, 9, 11, 10, 9, 0, 0}, {8, 13, 9, 8, 10, 8, 0, 0},
    {8, 11, 9, 11, 10, 11, 0, 0}, {8, 13, 9, 9, 10, 5, 0, 0}, {8, 12, 9, 11, 10, 8, 0, 0},
    {8, 13, 9, 9, 10, 2, 0, 0}, {8, 13, 9, 8, 10, 6, 0, 0}, {8, 12, 9, 11, 10, 7, 0, 0},
    {8, 13, 9, 7, 10, 7, 0, 0}, {8, 12, 9, 11, 10, 6, 0, 0}, {8, 12, 9, 10, 10, 9, 0, 0},
    {8, 11, 9, 11, 10, 10, 0, 0}, {8, 12, 9, 11, 10, 2, 0, 0}, {8, 12, 9, 11, 10, 0, 0, 0},
    {8, 12, 9, 10, 10, 8, 0, 0}, {8, 13, 9, 6, 10, 4, 0, 0}, {8, 13, 9, 5, 10, 5, 0, 0},
    {8, 13, 9, 5, 10, 4, 0, 0}, {8, 12, 9, 9, 10, 9, 0, 0}, {8, 13, 9, 4, 10, 3, 0, 0},
    {8, 11, 9, 11, 10, 9, 0, 0}, {8, 12, 9, 10, 10, 5, 0, 0}, {8, 11, 9, 10, 10, 10, 0, 0},
    {8, 12, 9, 9, 10, 8, 0, 0}, {8, 11, 9, 11, 10, 8, 0, 0}, {8, 12, 9, 10, 10, 0, 0, 0},
    {8, 12, 9, 10, 10, 0, 0, 0}, {8, 12, 9, 9, 10, 7, 0, 0}, {8, 11, 9, 11, 10, 7, 0, 0},
    {8, 12, 9, 9, 10, 6, 0, 0}, {8, 11, 9, 11, 10, 6, 0, 0}, {8, 11, 9, 10, 10, 9, 0, 0},
    {8, 11, 9, 11, 10, 5, 0, 0}, {8, 10, 9, 10, 10, 10, 0, 0}, {8, 11, 9, 11, 10, 2, 0, 0},
    {8, 11, 9, 10, 10, 8, 0, 0}, {8, 12, 9, 7, 10, 7, 0, 0}, {8, 12, 9, 8, 10, 4, 0, 0},
    {8, 12, 9, 7, 10, 6, 0, 0}, {8, 11, 9, 9, 10, 9, 0, 0}, {8, 12, 9, 6, 10, 6, 0, 0},
    {8, 10, 9, 10, 10, 9, 0, 0}, {8, 12, 9, 7, 10, 3, 0, 0}, {8, 11, 9, 10, 10, 5, 0, 0},
    {8, 11, 9, 9, 10, 8, 0, 0}, {8, 11, 9, 10, 10, 3, 0, 0}, {8, 10, 9, 10, 10, 8, 0, 0},
    {8, 11, 9, 10, 10, 0, 0, 0}, {8, 11, 9, 9, 10, 7, 0, 0}, {8, 11, 9, 8, 10, 8, 0, 0},
    {8, 10, 9, 10, 10, 7, 0, 0}, {8, 10, 9, 9, 10, 9, 0, 0}, {8, 12, 9, 1, 10, 1, 0, 0},
    {8, 10, 9, 10, 10, 6, 0, 0}, {8, 11, 9, 8, 10, 7, 0, 0}, {8, 10, 9, 10, 10, 5, 0, 0},
    {8, 10, 9, 9, 10, 8, 0, 0}, {8, 10, 9, 10, 10, 2, 0, 0}, {8, 10, 9, 10, 10, 1, 0, 0},
    {8, 10, 9, 10, 10, 0, 0, 0}, {8, 9, 9, 9, 10, 9, 0, 0}, {8, 10, 9, 8, 10, 8, 0, 0},
    {8, 11, 9, 8, 10, 1, 0, 0}, {8, 10, 9, 9, 10, 6, 0, 0}, {8, 11, 9, 7, 10, 4, 0, 0},
    {8, 10, 9, 9, 10, 5, 0, 0}, {8, 9, 9, 9, 10, 8, 0, 0}, {8, 10, 9, 9, 10, 3, 0, 0},
    {8, 10, 9, 8, 10, 6, 0, 0}, {8, 10, 9, 9, 10, 0, 0, 0}, {8, 9, 9, 9, 10, 7, 0, 0},
    {8, 9, 9, 8, 10, 8, 0, 0}, {8, 10, 9, 8, 10, 4, 0, 0}, {8, 9, 9, 9, 10, 6, 0, 0},
    {8, 10, 9, 8, 10, 1, 0, 0}, {8, 9, 9, 9, 10, 5, 0, 0}, {8, 9, 9, 8, 10, 7, 0, 0},
    {8, 8, 9, 8, 10, 8, 0, 0}, {8, 9, 9, 9, 10, 2, 0, 0}, {8, 9, 9, 8, 10, 6, 0, 0},
    {8, 9, 9, 9, 10, 0, 0, 0}, {8, 9, 9, 7, 10, 7, 0, 0}, {8, 8, 9, 8, 10, 7, 0, 0},
    {8, 9, 9, 7, 10, 6, 0, 0}, {8, 9, 9, 8, 10, 2, 0, 0}, {8, 8, 9, 8, 10, 6, 0, 0},
    {8, 9, 9, 6, 10, 6, 0, 0}, {8, 8, 9, 7, 10, 7, 0, 0}, {8, 8, 9, 8, 10, 4, 0, 0},
    {8, 8, 9, 7, 10, 6, 0, 0}, {8, 8, 9, 8, 10, 2, 0, 0}, {8, 7, 9, 7, 10, 7, 0, 0},
    {8, 8, 9, 6, 10, 6, 0, 0}, {8, 8, 9, 7, 10, 4, 0, 0}, {8, 7, 9, 7, 10, 6, 0, 0},
    {8, 8, 9, 6, 10, 5, 0, 0}, {8, 8, 9, 6, 10, 4, 0, 0}, {8, 7, 9, 6, 10, 6, 0, 0},
    {8, 7, 9, 7, 10, 4, 0, 0}, {8, 8, 9, 5, 10, 4, 0, 0}, {8, 6, 9, 6, 10, 6, 0, 0},
    {8, 7, 9, 6, 10, 4, 0, 0}, {8, 7, 9, 5, 10, 5, 0, 0}, {8, 6, 9, 6, 10, 5, 0, 0},
    {8, 6, 9, 6, 10, 4, 0, 0}, {8, 6, 9, 5, 10, 5, 0, 0}, {8, 6, 9, 6, 10, 2, 0, 0},
    {8, 6, 9, 5, 10, 4, 0, 0}, {8, 5, 9, 5, 10, 5, 0, 0}, {8, 6, 9, 5, 10, 2, 0, 0},
    {8, 5, 9, 5, 10, 4, 0, 0}, {8, 5, 9, 4, 10, 4, 0, 0}, {8, 5, 9, 5, 10, 2, 0, 0},
    {8, 4, 9, 4, 10, 4, 0, 0}, {8, 4, 9, 4, 10, 3, 0, 0}, {8, 4, 9, 4, 10, 2, 0, 0},
    {8, 4, 9, 3, 10, 3, 0, 0}, {8, 3, 9, 3, 10, 3, 0, 0}, {8, 3, 9, 3, 10, 2, 0, 0},
    {8, 3, 9, 2, 10, 2, 0, 0}, {8, 2, 9, 2, 10, 2, 0, 0}, {8, 2, 9, 2, 10, 1, 0, 0},
    {8, 1, 9, 1, 10, 1, 0, 0}, {8, 2, 9, 1, 10, 0, 0, 0}, {8, 1, 9, 1, 10, 0, 0, 0},
    {8, 1, 9, 0, 10, 0, 0, 0}, {8, 0, 9, 0, 10, 0, 0, 0}, {8, 14, 9, 13, 10, 12, 0, 0},
    {8, 15, 9, 3, 10, 0, 0, 0}, {8, 15, 9, 3, 10, 0, 0, 0}, {8, 15, 9, 3, 10, 0, 0, 0},
    {8, 15, 9, 3, 10, 0, 0, 0}, {8, 15, 9, 3, 10, 0, 0, 0}, {8, 15, 9, 3, 10, 0, 0, 0},
    {8, 14, 9, 13, 10, 11, 0, 0}, {8, 14, 9, 13, 10, 11, 0, 0}, {8, 14, 9, 13, 10, 11, 0, 0},
    {8, 14, 9, 13, 10, 11, 0, 0}, {8, 14, 9, 13, 10, 11, 0, 0}, {8, 14, 9, 13, 10, 11, 0, 0},
    {8, 14, 9, 13, 10, 11, 0, 0}, {8, 14, 9, 13, 10, 10, 0, 0}, {8, 14, 9, 13, 10, 10, 0, 0},
    {8, 14, 9, 13, 10, 10, 0, 0}, {8, 14, 9, 13, 10, 10, 0, 0}, {8, 14, 9, 12, 10, 12, 0, 0},
    {8, 14, 9, 13, 10, 0, 0, 0}, {8, 13, 9, 13, 10, 13, 0, 0}, {8, 13, 9, 13, 10, 13, 0, 0},
    {8, 13, 9, 13, 10, 13, 0, 0}, {8, 13, 9, 13, 10, 13, 0, 0}, {8, 13, 9, 13, 10, 13, 0, 0},
    {8, 13, 9, 13, 10, 13, 0, 0}, {8, 14, 9, 12, 10, 11, 0, 0}, {8, 14, 9, 12, 10, 11, 0, 0},
    {8, 14, 9, 12, 10, 11, 0, 0}, {8, 14, 9, 12, 10, 11, 0, 0}, {8, 14, 9, 12, 10, 11, 0, 0},
    {8, 14, 9, 12, 10, 11, 0, 0}, {8, 14, 9, 12, 10, 11, 0, 0}, {8, 14, 9, 12, 10, 11, 0, 0},
    {8, 14, 9, 12, 10, 10, 0, 0}, {8, 14, 9, 12, 10, 10, 0, 0}, {8, 14, 9, 12, 10, 10, 0, 0},
    {8, 14, 9, 12, 10, 10, 0, 0}, {8, 13, 9, 13, 10, 12, 0, 0}, {8, 13, 9, 13, 10, 12, 0, 0},
    {8, 14, 9, 12, 10, 9, 0, 0}, {8, 14, 9, 12, 10, 9, 0, 0}, {8, 14, 9, 12, 10, 5, 0, 0},
    {8, 14, 9, 12, 10, 0, 0, 0}, {8, 14, 9, 12, 10, 0, 0, 0}, {8, 14, 9, 11, 10, 11, 0, 0},
    {8, 14, 9, 11, 10, 11, 0, 0}, {8, 14, 9, 11, 10, 11, 0, 0}, {8, 14, 9, 11, 10, 11, 0, 0},
    {8, 14, 9, 11, 10, 10, 0, 0}, {8, 14, 9, 11, 10, 10, 0, 0}, {8, 14, 9, 11, 10, 10, 0, 0},
    {8, 13, 9, 13, 10, 11, 0, 0}, {8, 13, 9, 13, 10, 11, 0, 0}, {8, 13, 9, 13, 10, 11, 0, 0},
    {8, 14, 9, 11, 10, 9, 0, 0}, {8, 14, 9, 11, 10, 9, 0, 0}, {8, 14, 9, 11, 10, 9, 0, 0},
    {8, 13, 9, 12, 10, 12, 0, 0}, {8, 13, 9, 13, 10, 10, 0, 0}, {8, 14, 9, 11, 10, 7, 0, 0},
    {8, 14, 9, 11, 10, 0, 0, 0}, {8, 14, 9, 11, 10, 0, 0, 0}, {8, 13, 9, 13, 10, 9, 0, 0},
    {8, 13, 9, 13, 10, 9, 0, 0}, {8, 14, 9, 10, 10, 9, 0, 0}, {8, 13, 9, 13, 10, 8, 0, 0},
    {8, 13, 9, 13, 10, 7, 0, 0}, {8, 13, 9, 13, 10, 4, 0, 0}, {8, 13, 9, 13, 10, 0, 0, 0},
    {8, 14, 9, 10, 10, 4, 0, 0}, {8, 14, 9, 9, 10, 9, 0, 0}, {8, 14, 9, 9, 10, 9, 0, 0},
    {8, 13, 9, 12, 10, 11, 0, 0}, {8, 14, 9, 9, 10, 8, 0, 0}, {8, 14, 9, 9, 10, 8, 0, 0},
    {8, 14, 9, 9, 10, 7, 0, 0}, {8, 14, 9, 8, 10, 8, 0, 0}, {8, 14, 9, 9, 10, 1, 0, 0},
    {8, 12, 9, 12, 10, 12, 0, 0}, {8, 13, 9, 12, 10, 10, 0, 0}, {8, 14, 9, 8, 10, 6, 0, 0},
    {8, 14, 9, 7, 10, 7, 0, 0}, {8, 14, 9, 8, 10, 0, 0, 0}, {8, 14, 9, 7, 10, 5, 0, 0},
    {8, 14, 9, 6, 10, 6, 0, 0}, {8, 13, 9, 12, 10, 9, 0, 0}, {8, 14, 9, 5, 10, 5, 0, 0},
    {8, 14, 9, 4, 10, 4, 0, 0}, {8, 13, 9, 12, 10, 8, 0, 0}, {8, 13, 9, 11, 10, 11, 0, 0},
    {8, 14, 9, 0, 10, 0, 0, 0}, {8, 13, 9, 12, 10, 6, 0, 0}, {8, 13, 9, 12, 10, 5, 0, 0},
    {8, 13, 9, 12, 10, 2, 0, 0}, {8, 12, 9, 12, 10, 11, 0, 0}, {8, 12, 9, 12, 10, 11, 0, 0},
    {8, 13, 9, 11, 10, 10, 0, 0}, {8, 13, 9, 11, 10, 10, 0, 0}, {8, 13, 9, 11, 10, 10, 0, 0},
    {8, 13, 9, 11, 10, 10, 0, 0}, {8, 12, 9, 12, 10, 10, 0, 0}, {8, 12, 9, 12, 10, 10, 0, 0},
    {8, 12, 9, 12, 10, 10, 0, 0}, {8, 13, 9, 11, 10, 9, 0, 0}, {8, 13, 9, 11, 10, 9, 0, 0},
    {8, 13, 9, 10, 10, 10, 0, 0}, {8, 13, 9, 10, 10, 10, 0, 0}, {8, 13, 9, 10, 10, 10, 0, 0},
    {8, 12, 9, 12, 10, 9, 0, 0}, {8, 12, 9, 12, 10, 9, 0, 0}, {8, 12, 9, 12, 10, 9, 0, 0},
    {8, 13, 9, 11, 10, 6, 0, 0}, {8, 12, 9, 11, 10, 11, 0, 0}, {8, 12, 9, 12, 10, 8, 0, 0},
    {8, 13, 9, 11, 10, 0, 0, 0}, {8, 13, 9, 11, 10, 0, 0, 0}, {8, 12, 9, 12, 10, 7, 0, 0},
    {8, 12, 9, 12, 10, 6, 0, 0}, {8, 12, 9, 12, 10, 5, 0, 0}, {8, 12, 9, 12, 10, 3, 0, 0},
    {8, 12, 9, 12, 10, 1, 0, 0}, {8, 12, 9, 11, 10, 10, 0, 0}, {8, 13, 9, 10, 10, 5, 0, 0},
    {8, 13, 9, 10, 10, 4, 0, 0}, {8, 13, 9, 10, 10, 2, 0, 0}, {8, 13, 9, 9, 10, 8, 0, 0},
    {8, 13, 9, 9, 10, 8, 0, 0},
};
FMP_AT(0x2966c) const uint32_t sound_lengths[SOUND_ENTRIES] = {
    0xe06, 0x1098, 0x5ec, 0x40e, 0x1694, 0x17a4, 0x174e, 0x4ea, 0x2400, 0x16bc, 0x13ae, 0x15ec, 0xc89, 0x1935,
};
FMP_AT(0x29f46) struct music_step music_steps[MUSIC_STEP_SLOTS] = {
    {0, 0x7aed, 0x28}, {0, 0x597f, 0x28}, {0, 0x7695, 0x28}, {0, 0x781f, 0x28}, {0, 0x7695, 0x28}, {0, 0x1e5f, 0x28},
    {0, 0x592d, 0x28}, {0, 0x7695, 0x28}, {0, 0x781f, 0x28}, {0, 0x7695, 0x28}, {0, 0x1e5f, 0x28}, {0, 0x592d, 0x28},
    {0, 0x7aed, 0x28}, {0, 0x582d, 0x28}, {0, 0x1d87, 0x28}, {0, 0x582d, 0x28}, {0, 0x1d87, 0x28}, {0, 0x582d, 0x28},
    {0, 0x3b57, 0x28}, {0, 0x592d, 0x28}, {0, 0x582d, 0x28}, {0, 0x1d87, 0x28}, {0, 0x582d, 0x28}, {0, 0x1d87, 0x28},
    {0, 0x582d, 0x28}, {0, 0x3b57, 0x28}, {0, 0x592d, 0x28}, {0, 0x7695, 0x28}, {0, 0x781f, 0x28}, {0, 0x7695, 0x28},
    {0, 0x597f, 0x28}, {0, 0x1d87, 0x28}, {0, 0x582d, 0x28}, {0, 0x3b57, 0x28}, {0, 0x592d, 0x28}, {0, 0x597f, 0x28},
    {0, 0x768f, 0x28}, {0, 0x768f, 0x28}, {0, 0x768f, 0x28}, {0, 0x7aed, 0x28}, {0, 0x781f, 0x50}, {0, 0x781f, 0x50},
    {0, 0x768f, 0x50}, {0, 0x768f, 0x50}, {0, 0x582d, 0x28}, {0, 0x3b57, 0x28}, {0, 0x592d, 0x28}, {0, 0x0, 0x0},
};
FMP_AT(0x2a126) const uint8_t music_order[MUSIC_ORDER_BYTES] = {
    9, 7, 4, 5, 4, 6, 3, 4, 5, 4, 6, 3, 9, 0, 1, 0, 1, 0, 2, 3, 0, 1, 0, 1,
    0, 2, 3, 4, 5, 4, 7, 1, 0, 2, 3, 7, 8, 8, 8, 9, 5, 5, 8, 8, 0, 2, 3, 255,
};

/* $257EA: a silenced effect */
void sfx_none(void)
{
}

/* $24A24 (asm): the sample ends at the IRQ's next pass: one repeat left, read pointer at the end. On the ST the
 * IRQ reads these between any two stores; the original stores them in this order. */
void stop_sample(void)
{
    sample_repeats = 1;
    sample_read_ptr = sample_end_ptr;
}

/* $24A0E (asm): the IRQ restarts the current sample: read pointer at its start, end pointer at its end */
void rewind_sample(void)
{
    sample_read_ptr = sample_start;
    sample_end_ptr = sample_end;
}

/* $249F2: a looping sample (SAMPLE_LOOPING repeats) that is playing ends at its next pass */
void stop_looping_sample(void)
{
    if (sample_playing && sample_repeats == SAMPLE_LOOPING)
        stop_sample();
}

/* $26000: the music flag cleared and the sample (the music's) stopped */
void stop_music(void)
{
    music_mode = 0;
    stop_sample();
}

/* $26088: the music stopped, the current sample left to end (sample_playing, which the Timer A interrupt clears,
 * waited for at the original's re-read of it), then its block freed; nothing freed when the kit's cap ends the wait
 * (the case is void) */
void unload_music(void)
{
    stop_music();
    if (!sample_waited_out(UNLOAD_MUSIC_WAIT_PC))
        return;
    gemdos_mfree(music_block);
}

/* $26012: musique.pak into music_block, then music_steps built from music_order: each step's sample pointer is its
 * entry's, and a 0 pointer closes the sequence */
void load_music(void)
{
    uint8_t *entries[MUSIC_ENTRIES];
    music_block = load_pak_resource("musique", entries);
    int16_t step = 0;
    for (; music_order[step] != MUSIC_ORDER_END; step++)
        music_steps[step].sample = entries[music_order[step]];
    music_steps[step].sample = 0;
}

/* $255B8: sonful.pak, its entry pointers straight into sound_samples */
void load_sounds(void)
{
    sounds_block = load_pak_resource("sonful", sound_samples);
}

/* $254A4 (supervisor): Timer A's interrupt unmasked and enabled (bit 5 of IMRA and IERA), the MFP's end of
 * interrupt automatic (VR bit 3 cleared) */
void enable_timer_a(void)
{
    hw_bset8(MFP_IMRA, MFP_TIMER_A_BIT);         /* the original's ori.b #$20: the same read-modify-write */
    hw_bset8(MFP_IERA, MFP_TIMER_A_BIT);
    hw_bclr8(MFP_VR, MFP_VR_SOFTWARE_EOI_BIT);
}

/* $254BE (supervisor): every tone period (registers 0-5) and volume (8-10) 0 and the mixer (7) all off */
void ym_silence_all(void)
{
    for (unsigned reg = YM_TONE_FIRST; reg <= YM_TONE_LAST; reg++)
        psg_port_write(reg, 0);
    psg_port_write(YM_MIXER, YM_MIXER_ALL_OFF);
    for (unsigned reg = YM_VOLUME_A; reg <= YM_VOLUME_C; reg++)
        psg_port_write(reg, 0);
}

/* the MFP registers save_mfp_state reads, in its order, each with its byte in mfp_saved; restore_mfp_state puts them
 * back in the reverse order */
static const struct { uint32_t reg; uint8_t saved; } mfp_regs[] = {
    {MFP_IERA, MFP_SAVED_IERA}, {MFP_IERB, MFP_SAVED_IERB}, {MFP_IMRA, MFP_SAVED_IMRA}, {MFP_IMRB, MFP_SAVED_IMRB},
    {MFP_TADR, MFP_SAVED_TADR}, {MFP_TACR, MFP_SAVED_TACR}, {MFP_VR, MFP_SAVED_VR},
};
#define MFP_REGS            (sizeof mfp_regs / sizeof mfp_regs[0])

/* $25560 (supervisor): the seven MFP registers the sample player takes over, read into mfp_saved for
 * restore_mfp_state -- TADR read is Timer A's live count, which restore_mfp_state then writes back as the reload */
void save_mfp_state(void)
{
    for (unsigned n = 0; n < MFP_REGS; n++)
        mfp_saved[mfp_regs[n].saved] = hw_read8(mfp_regs[n].reg);
}

/* $2552A (supervisor): the seven MFP registers save_mfp_state kept put back */
void restore_mfp_state(void)
{
    for (unsigned n = MFP_REGS; n-- > 0;)
        hw_write8(mfp_regs[n].reg, mfp_saved[mfp_regs[n].saved]);
}

/* $25470 (supervisor; glue: d0 the rate): Timer A stopped, then its data the rate and its control /4 -- or, from
 * TIMER_A_SLOW_RATE on (a signed word compare), the rate shifted left twice (its low byte) and /16 */
void set_timer_a_rate(uint32_t rate)
{
    int16_t word = (int16_t)rate;
#ifdef FMP_STE
    ste_timer_rate((uint16_t)word);              /* the DMA's resampler follows it (include/ste.h) */
#endif
    hw_write8(MFP_TACR, MFP_TIMER_STOP);
    if (word < TIMER_A_SLOW_RATE) {
        hw_write8(MFP_TADR, (uint8_t)word);
        hw_write8(MFP_TACR, MFP_TIMER_DIV_4);
    } else {
        hw_write8(MFP_TADR, (uint8_t)((uint16_t)word << TIMER_A_SLOW_SHIFT));
        hw_write8(MFP_TACR, MFP_TIMER_DIV_16);
    }
}

/* the MFP clocks between two of Timer A's ticks at set_timer_a_rate's word: its data byte (0 counts 256) times its
 * prescaler. Not the original's: the release build's DMA sound and the tide's dissolve read it. */
uint32_t timer_a_period(uint16_t rate)
{
    int16_t word = (int16_t)rate;
    int slow = word >= TIMER_A_SLOW_RATE;
    uint8_t data = slow ? (uint8_t)((uint16_t)word << TIMER_A_SLOW_SHIFT) : (uint8_t)word;
    return (uint32_t)(slow ? MFP_PRESCALE_16 : MFP_PRESCALE_4) * (data ? data : MFP_DATA_ZERO_COUNT);
}

/* the same rate in Hz (src/ste_sound.c resamples at it) */
uint32_t timer_a_hz(uint16_t rate)
{
    return MFP_CLOCK_HZ / timer_a_period(rate);
}

#ifndef FMP_PINNED
/* THE SAMPLE'S TIME LEFT, in MFP clocks (the release build's tide dissolve paces on it): the current pass's bytes from
 * the read pointer (and the end's own tick) at the current rate, then each pass still to come at its bent rate (the
 * repeating handler's sample_repeat_end: sample_repeats passes, sample_pitch_step added at each). 0 when nothing
 * plays, the sample loops until stopped, or the music plays (music_irq's steps: none of these words tell its end).
 * The interrupt (on an STE, the VBL's refill) moves these words between two reads: read again until the passes and
 * the rate are the same on both sides of the pointer's read. */
uint32_t sample_clocks_left(void)
{
    uint16_t repeats, rate;
    const uint8_t *at, *end;
    do {
        repeats = sample_repeats;
        rate = sample_rate;
        at = sample_read_ptr;
        end = sample_end_ptr;
    } while (repeats != sample_repeats || rate != sample_rate);
    if (!sample_playing || music_mode || (sample_mode && repeats == SAMPLE_LOOPING))
        return 0;
    int32_t bytes = (int32_t)(end - at) + 1;
    uint32_t left = bytes > 0 ? (uint32_t)bytes * timer_a_period(rate) : 0;
    uint32_t pass = (uint32_t)(sample_end - sample_start) + 1;
    for (uint16_t more = sample_mode && repeats ? (uint16_t)(repeats - 1) : 0; more; more--) {
        rate = (uint16_t)(rate + sample_pitch_step);
        left += pass * timer_a_period(rate);
    }
    return left;
}
#endif

/* $25462 (supervisor; glue: a0 the handler): the Timer A vector set, interrupts masked meanwhile (the caller's SR
 * is d0 back, which no C caller reads) */
void set_timer_a_vector(uint32_t handler)
{
    wr32(LOW_MEMORY + TIMER_A_VECTOR, handler);
}

/* the caller's SR kept and interrupts masked (IPL 7) while the sample player rewires Timer A */
static uint16_t mask_interrupts_saving_sr(void)
{
    uint16_t sr = 0;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) :: "cc", "memory");
    return sr;
}

static void restore_interrupts(uint16_t sr)
{
    __asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "cc", "memory");
}

/* the two starts' common tail: Timer A enabled, the YM silenced, `handler` on the vector, sample_playing set */
static void start_timer_a(uint32_t handler)
{
    enable_timer_a();
    ym_silence_all();
    set_timer_a_vector(handler);
    sample_playing = 1;
#ifdef FMP_STE
    ste_sound_started();                         /* the release build: the DMA plays it on an STE (include/ste.h) */
#endif
}

/* $24A38 (supervisor, by play_sample's Supexec): the current sample from its start, the MFP state saved, Timer A
 * at sample_rate on the one-pass or the repeating handler (sample_mode) */
void start_sample_sv(void)
{
    uint16_t sr = mask_interrupts_saving_sr();
    sample_read_ptr = sample_start;
    sample_end_ptr = sample_end;
    save_mfp_state();
    set_timer_a_vector(TIMER_A_IDLE_IRQ);
    set_timer_a_rate(sample_rate);
    start_timer_a(sample_mode ? SAMPLE_IRQ_REPEAT : SAMPLE_IRQ_ONCE);
    restore_interrupts(sr);
}

/* $24A9E (supervisor): the music from music_sequence's first step -- its sample, length and rate -- with
 * music_seq_ptr left on the next step, on music_irq */
void start_music_sv(void)
{
    uint16_t sr = mask_interrupts_saving_sr();
    set_timer_a_vector(TIMER_A_IDLE_IRQ);
    save_mfp_state();
    const struct music_step *step = music_sequence;
    music_seq_ptr = step;
    const uint8_t *start = step->sample;
    sample_read_ptr = start;
    sample_end_ptr = start + step->length;
    set_timer_a_rate(step->rate);
    music_seq_ptr = step + 1;
    start_timer_a(MUSIC_IRQ);
    restore_interrupts(sr);
}

/* play_sample's busy-waits on sample_playing (a word the sample IRQ clears): the original's re-read of it */
#define WAIT_FOR_END_PC     0x24948u
#define CUT_WAIT_PC         0x2495eu
#define RESTART_CUT_WAIT_PC 0x249aau

/* until sample_playing reads 0 at the wait at `site`; 0 when the model's cap ran out (the case is void) */
int sample_waited_out(uint32_t site)
{
    uint16_t playing;
    do {
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&sample_playing), site, &playing))
            return 0;
    } while (playing);
    return 1;
}

/* the playing sample stopped at the IRQ's next pass, then waited out; a sample not playing passes straight on */
static int cut_sample(uint32_t site)
{
    if (!sample_playing)
        return 1;
    stop_sample();
    return sample_waited_out(site);
}

/* the sample's id and passes, as both of play_sample's starts (the rewind in place and the Supexec) store them */
static void note_sample(int16_t sfx_id, int16_t repeats)
{
    sample_current_id = sfx_id;
    sample_started = 1;
    sample_repeats = (uint16_t)repeats;
}

/* $24918: `length` bytes from `data` at `rate` through Timer A (start_sample_sv, by Supexec); `mode` nonzero repeats
 * it `repeats` times (SAMPLE_LOOPING: until stopped), the rate bent by `pitch_step` at each. The sample's fields
 * are stored first, whatever `wait_mode` (enum sample_wait; any other value starts at once) then does with one
 * already playing. */
void play_sample(const uint8_t *data, uint32_t length, int16_t rate, int16_t mode, int16_t repeats, int16_t wait_mode,
                 int16_t pitch_step, int16_t sfx_id)
{
    sample_rate = (uint16_t)rate;
    sample_mode = (uint16_t)mode;
    sample_start = data;
    sample_end = data + length;
    sample_pitch_step = (uint16_t)pitch_step;
    switch (wait_mode) {
    case SAMPLE_WAIT_FOR_END:
        if (!sample_waited_out(WAIT_FOR_END_PC))
            return;
        break;
    case SAMPLE_CUT:
        if (!cut_sample(CUT_WAIT_PC))
            return;
        break;
    case SAMPLE_SKIP:
        if (sample_playing)
            return;
        break;
    case SAMPLE_RESTART_SAME:
        if (sample_playing && sample_current_id == sfx_id) {
            note_sample(sfx_id, repeats);
            rewind_sample();
            return;
        }
        if (!cut_sample(RESTART_CUT_WAIT_PC))
            return;
        break;
    }
    note_sample(sfx_id, repeats);
    SUPEXEC(START_SAMPLE_SV, start_sample_sv);
}

/* $25FDE: the music from `sequence` (music_steps' layout), music_mode set, started by Supexec (start_music_sv) */
void start_music(const struct music_step *sequence)
{
    music_sequence = sequence;
    music_mode = MUSIC_LOOPING;
    SUPEXEC(START_MUSIC_SV, start_music_sv);
}

/* ---- the sound effects: sonful.pak entry `id` (sound_samples, sound_lengths) by play_sample, cutting whatever
 * plays, the entry number its sfx id ---- */

/* `length` bytes of entry `id`; `mode` nonzero repeats it `repeats` times, the rate bent by `pitch_step` at each */
static void play_effect_head(int16_t id, uint32_t length, int16_t rate, int16_t mode, int16_t repeats, int16_t pitch_step)
{
    play_sample(sound_samples[id], length, rate, mode, repeats, SAMPLE_CUT, pitch_step, id);
}

/* ...the whole entry */
static void play_effect(int16_t id, int16_t rate, int16_t mode, int16_t repeats, int16_t pitch_step)
{
    play_effect_head(id, sound_lengths[id], rate, mode, repeats, pitch_step);
}

/* ...once, without a bend */
static void play_effect_once(int16_t id, int16_t rate)
{
    play_effect(id, rate, SAMPLE_MODE_ONCE, 0, 0);
}

/* ...looping until stop_looping_sample */
static void play_effect_looping(int16_t id, int16_t rate)
{
    play_effect(id, rate, SAMPLE_MODE_REPEAT, SAMPLE_LOOPING, 0);
}

/* $255DC */
void sfx_00(void)
{
    play_effect_once(0, SFX_RATE);
}

/* $257F2 */
void sfx_01(void)
{
    play_effect_once(1, SFX_RATE);
}

/* $2568E */
void sfx_02(void)
{
    play_effect_once(2, SFX_RATE);
}

/* $256BA */
void sfx_04(void)
{
    play_effect_once(4, SFX_RATE);
}

/* $256E6: sfx_04's twin */
void sfx_04_b(void)
{
    play_effect_once(4, SFX_RATE);
}

/* $25632 */
void sfx_07(void)
{
    play_effect_looping(7, SFX_RATE);
}

/* $25662 */
void sfx_10(void)
{
    play_effect_once(10, SFX_RATE);
}

/* $257BE */
void sfx_11(void)
{
    play_effect_once(11, SFX_RATE_LOW);
}

/* $25866 */
void sfx_12(void)
{
    play_effect_looping(12, SFX_RATE);
}

/* $25896 */
void sfx_12_b(void)
{
    play_effect_looping(12, SFX_RATE_LOW);
}

/* $2592A */
void sfx_13(void)
{
    play_effect_once(13, SFX_RATE);
}


/* $25606: the shot (shot_effect, $20C74), entry 8's head */
void sfx_08(void)
{
    play_effect_head(8, SFX_08_LENGTH, SFX_RATE, SAMPLE_MODE_ONCE, 0, 0);
}

/* $25712 / $25744: entry 9 five times, its pitch rising / falling (a smaller Timer A count is a shorter period) */
void sfx_09(void)
{
    play_effect(9, SFX_RATE_LOW, SAMPLE_MODE_REPEAT, SFX_09_REPEATS, -SFX_09_PITCH_STEP);
}

void sfx_09_b(void)
{
    play_effect(9, SFX_RATE_09_B, SAMPLE_MODE_REPEAT, SFX_09_REPEATS, SFX_09_PITCH_STEP);
}

/* $258C6 / $258F8: entry 12's head thirty times, its pitch falling / rising */
void sfx_12_short(void)
{
    play_effect_head(12, SFX_12_SHORT_LENGTH, SFX_RATE, SAMPLE_MODE_REPEAT, SFX_12_SHORT_REPEATS, SFX_12_SHORT_PITCH_STEP);
}

void sfx_12_short_b(void)
{
    play_effect_head(12, SFX_12_SHORT_LENGTH, SFX_RATE_12_SHORT_B, SAMPLE_MODE_REPEAT, SFX_12_SHORT_REPEATS, -SFX_12_SHORT_PITCH_STEP);
}

/* $25776: entry `n` looping until stop_looping_sample */
void sfx_loop(int16_t n)
{
    play_effect_looping(n, SFX_RATE);
}

/* $2581E: entry `n` + 3 once (a word sum) */
void sfx_3_plus(int16_t n)
{
    play_effect_once((int16_t)(n + SFX_3_PLUS_FIRST), SFX_RATE);
}

/* ---- the sample player's Timer A handlers (each an interrupt: entered by the IRQ, left by `rte`) ---- */

/* the three YM2149 (register, value) pairs sample_ym_table holds for a sample byte -- the original's movep.l and
 * movep.w to $ff8800, which land on the select / data ports and their mirrors. On the 68000 written to the ports
 * directly (psg.h: a build for the ST writes the ports itself): the handlers run 15,360 times a second under the music,
 * about 520 cycles apart, and a call per pair made them three times the original's cycles, so the music lost ticks and
 * slowed (STATUS.md, "Speed on the ST"); the oracle sees the same bus writes either way. Elsewhere through
 * psg_port_write, the kit's door to whatever stands in for the chip. */
#ifdef __m68k__
#define PSG_SELECT_PORT     ((volatile uint8_t *)0xffff8800u)   /* short absolute: the 68000 sign-extends $8800 */
#define PSG_DATA_PORT       ((volatile uint8_t *)0xffff8802u)
#endif
static inline __attribute__((always_inline)) void sample_out(uint8_t sample)
{
    const uint8_t *entry = sample_ym_table[sample];
#pragma GCC unroll 3
    for (unsigned pair = 0; pair < SAMPLE_YM_PAIRS; pair++) {
#ifdef __m68k__
        *PSG_SELECT_PORT = entry[2 * pair];
        *PSG_DATA_PORT = entry[2 * pair + 1];
#else
        psg_port_write(entry[2 * pair], entry[2 * pair + 1]);
#endif
    }
}

/* the next sample byte, the read pointer past it; 1 when that ran beyond sample_end_ptr (a signed compare, as cmpa.l) */
static inline __attribute__((always_inline)) int sample_step(uint8_t *sample)
{
    const uint8_t *at = sample_read_ptr;
    *sample = *at;
    sample_read_ptr = at + 1;
    return (int32_t)ADDRESS_OF(at + 1) > (int32_t)ADDRESS_OF(sample_end_ptr);
}

/* the sample over: the idle handler on Timer A, the MFP as it was, sample_playing cleared */
static void sample_finished(void)
{
    set_timer_a_vector(TIMER_A_IDLE_IRQ);
    restore_mfp_state();
    sample_playing = 0;
}

/* THE TICK AND THE END. Each handler's tick (sample_step, then sample_out unless the sample ran past its end) runs
 * 15,360 times a second under the music. On the 68000 the handlers' stubs do the tick themselves, in the original's
 * instructions (atari/splice/splice.py, SAMPLE_TICK_IRQS: movep.l / movep.w to the PSG), and call C only at the end,
 * the *_end functions below: a C tick behind the generic stub took 434 cycles of the 520 between two ticks (the
 * original's 302), leaving the main program 8% of the machine and the samples late whenever another interrupt held
 * it -- a hiss over the music (STATUS.md "The music's hiss"). The handlers in C are the same tick and end, the
 * portable program's. */

/* sample_irq_once's end: finished */
void sample_once_end(void)
{
    sample_finished();
}

/* $24B02 (IRQ): one pass -- a sample byte out each tick until the end, then finished */
void sample_irq_once(void)
{
    uint8_t sample;
    if (sample_step(&sample))
        sample_once_end();
    else
        sample_out(sample);
}

/* $24B5A (IRQ): sample_repeats passes (SAMPLE_LOOPING: until stopped). At each end: one pass fewer (finished at none),
 * the rate bent by sample_pitch_step when nonzero, and the read pointer back at sample_start. */
void sample_irq_repeat(void)
{
    uint8_t sample;
    if (!sample_step(&sample)) {
        sample_out(sample);
        return;
    }
    sample_repeat_end();
}

/* sample_irq_repeat's end */
void sample_repeat_end(void)
{
    uint16_t repeats = sample_repeats;
    if (repeats != SAMPLE_LOOPING) {
        sample_repeats = --repeats;
        if (!repeats) {
            sample_finished();
            return;
        }
    }
    uint16_t step = sample_pitch_step;
    if (step) {
        uint16_t rate = (uint16_t)(step + sample_rate);
        sample_rate = rate;
        set_timer_a_rate(rate);
    }
    sample_read_ptr = sample_start;
}

/* $24BD6 (IRQ): the music's Timer A handler -- a sample byte out each tick, as sample_irq_once; at the step's end, with
 * music_mode clear the music is over (finished, as a sample). Else the next step at music_seq_ptr is taken: a 0 sample
 * ends the sequence, back to its first step when music_mode is MUSIC_LOOPING (start_music's) and finished otherwise.
 * The step's sample becomes the one read, Timer A takes its rate (the low word of the original's d0, all
 * set_timer_a_rate reads), music_seq_ptr moves past it. */
void music_irq(void)
{
    uint8_t sample;
    if (!sample_step(&sample)) {
        sample_out(sample);
        return;
    }
    music_step_end();
}

/* music_irq's end: the next step, or finished */
void music_step_end(void)
{
    uint8_t mode = music_mode;
    if (!mode) {
        sample_finished();
        return;
    }
    const struct music_step *step = music_seq_ptr;
    const uint8_t *data = step->sample;
    if (!data) {
        if (mode != MUSIC_LOOPING) {
            sample_finished();
            return;
        }
        step = music_sequence;
        music_seq_ptr = step;
        data = step->sample;
    }
    sample_read_ptr = data;
    sample_end_ptr = data + step->length;
    uint16_t rate = step->rate;
    music_seq_ptr = step + 1;
    set_timer_a_rate(rate);
}
