/* flood_fill_emblem and flood_fill (src/emblem.c, with the pixel helpers they use), cut out by
 * atari/release/test_fixes_host.py, on an emblem bank as the editor makes it (one 32 x 32 sprite at +4).
 *
 * Prints two lines:
 *   "outside N": a fill of a blank emblem from the grid's middle, and N the pixels it coloured past the 21 x 25 grid
 *     (columns EMBLEM_LEFT.. and rows EMBLEM_TOP.. on: bug 9 -- the original fills one column and one row past it);
 *   "wrong M of P": P random patterns of walls, each filled from an open pixel, and M those whose result differs from
 *     a plain breadth-first fill of the same 4-connected region within the variant's own bounds (bug 10 -- the
 *     original's seed list overflows into its count on a busy pattern and skips or repeats seeds). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "machine.h"
#include "emblem.h"
#include "misc.h"

#define BANK_BYTES  0x258
#define GROUPS      2
#define ROWS        32
#define WIDTH       (GROUPS * 16)
#define PATTERNS    2000
#define FILL_COLOUR 5
#define WALL_COLOUR 1

uint8_t *emblem_bank;
#define GUARD_WORDS 64                           /* the editor's second screen, where the release keeps its seeds: just */
#define GUARD_MARK  0x55aa                       /* the list's words, then a band that no fill may reach */
static int16_t spare[FILL_FRAME_WORDS + GUARD_WORDS];
uint8_t *spare_screen = (uint8_t *)spare;

/* the game's pak_entry: entry n at the container's start plus its n-th offset long */
uint8_t *pak_entry(uint8_t *container, int16_t index)
{
    return container + be32(container + 4 * index);
}

static uint8_t bank[BANK_BYTES];

static void blank(void)
{
    memset(bank, 0, sizeof bank);
    bank[3] = 4;
    bank[4] = GROUPS;
    bank[5] = ROWS;
    emblem_bank = bank;
}

static uint32_t seed = 12345;
static uint32_t next_random(void)
{
    seed = seed * 1103515245u + 12345u;
    return seed >> 16;
}

int main(void)
{
    uint8_t *sprite = bank + 4;
    for (int word = 0; word < GUARD_WORDS; word++)
        spare[FILL_FRAME_WORDS + word] = GUARD_MARK;
    blank();
    flood_fill_emblem(16, 15, FILL_COLOUR);
    int outside = 0;
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < WIDTH; x++)
            if (get_emblem_pixel(sprite, (int16_t)x, (int16_t)y) == FILL_COLOUR
                && (x >= EMBLEM_LEFT + GRID_COLUMNS || y >= EMBLEM_TOP + GRID_ROWS))
                outside++;
    printf("outside %d\n", outside);

    int wrong = 0;
    for (int pattern = 0; pattern < PATTERNS; pattern++) {
        blank();
        int density = 15 + (int)(next_random() % 30);          /* walls: 15..44 % of the pixels */
        for (int y = 0; y < ROWS; y++)
            for (int x = 0; x < WIDTH; x++)
                if ((int)(next_random() % 100) < density)
                    set_emblem_pixel(sprite, (int16_t)x, (int16_t)y, WALL_COLOUR);
        int sx, sy;
        do {
            sx = FILL_X_MIN + (int)(next_random() % (FILL_X_MAX - FILL_X_MIN + 1));
            sy = FILL_Y_MIN + (int)(next_random() % (FILL_Y_MAX - FILL_Y_MIN + 1));
        } while (get_emblem_pixel(sprite, (int16_t)sx, (int16_t)sy) != 0);
        /* the expected region: breadth-first over open pixels within the bounds, before the fill changes them */
        static uint8_t expect[ROWS][WIDTH];
        static int16_t queue[ROWS * WIDTH][2];
        memset(expect, 0, sizeof expect);
        int head = 0, tail = 0;
        expect[sy][sx] = 1;
        queue[tail][0] = (int16_t)sx, queue[tail++][1] = (int16_t)sy;
        while (head < tail) {
            int x = queue[head][0], y = queue[head++][1];
            static const int step[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (int d = 0; d < 4; d++) {
                int nx = x + step[d][0], ny = y + step[d][1];
                if (nx < FILL_X_MIN || nx > FILL_X_MAX || ny < FILL_Y_MIN || ny > FILL_Y_MAX || expect[ny][nx])
                    continue;
                if (get_emblem_pixel(sprite, (int16_t)nx, (int16_t)ny) != 0)
                    continue;
                expect[ny][nx] = 1;
                queue[tail][0] = (int16_t)nx, queue[tail++][1] = (int16_t)ny;
            }
        }
        flood_fill_emblem((int16_t)sx, (int16_t)sy, FILL_COLOUR);
        int differs = 0;
        for (int y = 0; y < ROWS && !differs; y++)
            for (int x = 0; x < WIDTH; x++)
                if ((get_emblem_pixel(sprite, (int16_t)x, (int16_t)y) == FILL_COLOUR) != expect[y][x]) {
                    differs = 1;
                    break;
                }
        wrong += differs;
    }
    printf("wrong %d of %d\n", wrong, PATTERNS);
    for (int word = 0; word < GUARD_WORDS; word++)
        if (spare[FILL_FRAME_WORDS + word] != GUARD_MARK)
            return 1;
    return 0;
}
