/* The release build's sample timing (src/sound.c's timer_a_period, timer_a_hz and sample_clocks_left), on the host:
 * atari/release/test_sample_time_host.py cuts the three out of sound.c and builds them with this file, which holds the
 * player's words they read and runs one case a line from stdin, printing the result:
 *     hz RATE                                             -> timer_a_hz(RATE)
 *     left PLAYING MUSIC MODE REPEATS RATE STEP LENGTH AT    -> sample_clocks_left(), the sample LENGTH bytes long,
 *                                                            the read pointer AT bytes into it (the end pointer at
 *                                                            LENGTH: sample_reload's) */
#include <stdio.h>
#include <string.h>

#include "sound.h"

#define SAMPLE_BYTES_MAX 0x10000
static uint8_t sample[SAMPLE_BYTES_MAX];

const uint8_t *volatile sample_read_ptr;
const uint8_t *volatile sample_end_ptr;
const uint8_t *volatile sample_start;
const uint8_t *sample_end;
volatile uint16_t sample_repeats;
volatile uint16_t sample_playing;
volatile uint8_t music_mode;
volatile uint16_t sample_rate;
uint16_t sample_mode;
volatile uint16_t sample_pitch_step;

int main(void)
{
    char what[8];
    while (scanf("%7s", what) == 1) {
        if (!strcmp(what, "hz")) {
            unsigned rate;
            if (scanf("%u", &rate) != 1)
                return 2;
            printf("%u\n", (unsigned)timer_a_hz((uint16_t)rate));
            continue;
        }
        unsigned playing, music, mode, repeats, rate, length, at;
        int step;
        if (scanf("%u %u %u %u %u %d %u %u", &playing, &music, &mode, &repeats, &rate, &step, &length, &at) != 8
            || length > SAMPLE_BYTES_MAX)
            return 2;
        sample_playing = (uint16_t)playing;
        music_mode = (uint8_t)music;
        sample_mode = (uint16_t)mode;
        sample_repeats = (uint16_t)repeats;
        sample_rate = (uint16_t)rate;
        sample_pitch_step = (uint16_t)step;
        sample_start = sample;
        sample_end = sample_end_ptr = sample + length;
        sample_read_ptr = sample + at;
        printf("%u\n", (unsigned)sample_clocks_left());
    }
    return 0;
}
