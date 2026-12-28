/* The STE's blitter for the release build (include/ste.h): the drawing it measurably speeds up, done by the blitter
 * while STE_USING(STE_BLITTER). Each entry answers 1 when the blitter did the work, 0 when the caller's 68000 code must
 * (the blitter off, or a case it does not take): the 68000 code stays the reference, verified against the original.
 *
 * SUPERVISOR. The blitter's registers are the hardware's: the game runs in user mode and reaches hardware through
 * Supexec, as the original does, so each job is one Supexec of a *_sv routine reading its arguments from `job`.
 *
 * HOG MODE IN SLICES. In hog mode the CPU stops until the blitter is done, interrupts too: a whole screen is 16 ms,
 * long enough for the keyboard ACIA to overrun. A job runs as slices of about SLICE_WORDS words (0.5 ms; a sprite's
 * pass in whole rows),
 * interrupts taken between them. A sample on the PSG (the DMA sound off) ticks every 65 us, which even a slice would
 * jitter: then the 68000 draws (ste_blitter_free). */
#include "ste.h"

#ifdef FMP_STE
#include "machine.h"
#include "tos.h"
#include "sound.h"
#include "gfx.h"

/* the blitter's registers ($FF8A00 on) */
#define BLITTER             0xffff8a00u
#define BLIT_W(offset)      (*(volatile uint16_t *)(BLITTER + (offset)))
#define BLIT_L(offset)      (*(volatile uint32_t *)(BLITTER + (offset)))
#define BLIT_B(offset)      (*(volatile uint8_t *)(BLITTER + (offset)))
#define SRC_XINC            0x20
#define SRC_YINC            0x22
#define SRC_ADDR            0x24
#define ENDMASK_1           0x28
#define ENDMASK_2           0x2a
#define ENDMASK_3           0x2c
#define DST_XINC            0x2e
#define DST_YINC            0x30
#define DST_ADDR            0x32
#define X_COUNT             0x36
#define Y_COUNT             0x38
#define HOP                 0x3a
#define OP                  0x3b
#define LINE_CONTROL        0x3c
#define SKEW                0x3d
#define HOP_SOURCE          2                    /* the source as it is (no halftone) */
#define OP_AND              1                    /* the destination ANDed with the source */
#define OP_SOURCE           3                    /* the destination becomes the source */
#define OP_OR               7                    /* the destination ORed with the source */
#define OP_NOT_S_AND_D      4                    /* the destination where the source is clear */
#define SKEW_BITS           0x0f

#define BUSY                0x80                 /* LINE_CONTROL: start / running */
#define HOG                 0x40                 /* ...the bus kept until done */
#define ALL_BITS            0xffffu              /* an end mask that keeps every bit */
#define WORD_BYTES          2
#define SLICE_WORDS         512                  /* about 0.5 ms of copying (8 cycles a word) */

static struct {
    const uint8_t *src;
    uint8_t *dst;
    uint32_t words;
} job;

/* the blitter may draw now: it is on, and no PSG sample needs its 65 us ticks (with the DMA sound on, none does) */
int ste_blitter_free(void)
{
    return STE_USING(STE_BLITTER) && (!sample_playing || STE_USING(STE_DMA_SOUND));
}

/* (supervisor) one hog-mode slice started, then waited for (the CPU is stopped meanwhile; the poll only covers a
 * blitter that is not) */
static void run_slice(void)
{
    BLIT_B(LINE_CONTROL) = BUSY | HOG;
    while (BLIT_B(LINE_CONTROL) & BUSY)
        ;
}

/* (supervisor) job.words words from job.src to job.dst, in order, a slice at a time */
static int32_t copy_sv(void)
{
    BLIT_W(ENDMASK_1) = ALL_BITS;
    BLIT_W(ENDMASK_2) = ALL_BITS;
    BLIT_W(ENDMASK_3) = ALL_BITS;
    BLIT_W(SRC_XINC) = WORD_BYTES;
    BLIT_W(SRC_YINC) = WORD_BYTES;
    BLIT_W(DST_XINC) = WORD_BYTES;
    BLIT_W(DST_YINC) = WORD_BYTES;
    BLIT_B(HOP) = HOP_SOURCE;
    BLIT_B(OP) = OP_SOURCE;
    BLIT_B(SKEW) = 0;
    BLIT_L(SRC_ADDR) = (uint32_t)(uintptr_t)job.src;
    BLIT_L(DST_ADDR) = (uint32_t)(uintptr_t)job.dst;
    for (uint32_t left = job.words; left;) {
        uint16_t slice = left < SLICE_WORDS ? (uint16_t)left : SLICE_WORDS;
        BLIT_W(X_COUNT) = slice;                 /* one line of `slice` words; the addresses carry on from the last */
        BLIT_W(Y_COUNT) = 1;
        run_slice();
        left -= slice;
    }
    return 0;
}

/* blit_sprite (src/gfx.c): a sprite of `groups` groups (four plane words each) and `rows` rows, `skip` source bytes
 * after each row, onto the screen at dst, shifted right by `skew` pixels (a shifted sprite reaches one group more) */
#define MASK_WORDS          4096                 /* the transparency mask's buffer: a larger sprite stays the 68000's */
#define SPRITE_MIN_WORDS    48                   /* groups x rows: below, the 68000 is faster (a pass's set-up and the
                                                  * Supexec outweigh the drawing; blit_check.py's benchmark with the
                                                  * blitter drawing them: 16x16 0.68 aligned, 0.95 shifted; 32x32
                                                  * shifted 1.18), and only shifted (32x32 aligned 0.83: the 68000's
                                                  * unshifted loop is cheap) */
static uint16_t *mask;                           /* ste_blit_alloc's; 0: the 68000 draws the sprites */
#ifdef FMP_STE_SELFTEST
extern volatile uint32_t ste_selftest_blits;
#endif
static struct {
    const uint8_t *src;
    uint8_t *dst;
    uint16_t groups, rows, skip, skew;
} sprite;

/* (supervisor) one pass over the sprite's rows: `words` words a row read from `from` (xinc, then the row's yinc) and
 * written to `to` (likewise), by `op`, shifted by the skew byte `skew`, the row's first and last words under
 * first / last */
static void sprite_pass(const void *from, int16_t from_xinc, int16_t from_yinc, void *to, int16_t to_xinc, int16_t to_yinc,
                        uint16_t words, uint16_t rows, uint8_t op, uint8_t skew, uint16_t first, uint16_t last)
{
    BLIT_W(SRC_XINC) = (uint16_t)from_xinc;
    BLIT_W(SRC_YINC) = (uint16_t)from_yinc;
    BLIT_W(DST_XINC) = (uint16_t)to_xinc;
    BLIT_W(DST_YINC) = (uint16_t)to_yinc;
    BLIT_L(SRC_ADDR) = (uint32_t)(uintptr_t)from;
    BLIT_L(DST_ADDR) = (uint32_t)(uintptr_t)to;
    BLIT_W(ENDMASK_1) = first;
    BLIT_W(ENDMASK_2) = ALL_BITS;
    BLIT_W(ENDMASK_3) = last;
    BLIT_W(X_COUNT) = words;
    BLIT_B(HOP) = HOP_SOURCE;
    BLIT_B(OP) = op;
    BLIT_B(SKEW) = skew;
    uint16_t slice_rows = rows;                  /* whole rows, about SLICE_WORDS; most passes are one slice, ... */
    if ((uint32_t)rows * words > SLICE_WORDS)    /* ... so the divide (a runtime call on the 68000) only when not */
        slice_rows = words < SLICE_WORDS ? (uint16_t)(SLICE_WORDS / words) : 1;
    for (uint16_t left = rows; left;) {
        uint16_t slice = left < slice_rows ? left : slice_rows;
        BLIT_W(Y_COUNT) = slice;                 /* the addresses carry on from the last slice's last row */
        run_slice();
        left = (uint16_t)(left - slice);
    }
}

/* (supervisor) the sprite drawn (transparent, shifted): the mask built (the OR of the four planes, a word per group),
 * then each plane: the screen cleared under the shifted mask, the shifted plane ORed in. A shifted row is one
 * destination word more than its source words, each read: the blitter's 32-bit register shifts a source word in per
 * destination word, so the first word's high bits (the last row's) and the last word's low bits (the word read past
 * the row) are spill, kept out by the end masks; the row step allows for the extra read. (Hatari's blitter leaves the
 * first word's spill clear: a mutant without that mask survives there; the mask stays, as the hardware is described.)
 */
static int32_t sprite_sv(void)
{
    uint16_t groups = sprite.groups, rows = sprite.rows, row_bytes = (uint16_t)(groups * GROUP_BYTES + sprite.skip);
    int16_t plane_yinc = (int16_t)(row_bytes - (groups - 1) * GROUP_BYTES);
    for (int plane = 0; plane < PLANES; plane++)
        sprite_pass(sprite.src + plane * WORD_BYTES, GROUP_BYTES, plane_yinc, mask, WORD_BYTES, WORD_BYTES, groups, rows,
                    plane ? OP_OR : OP_SOURCE, 0, ALL_BITS, ALL_BITS);
    uint8_t skew = (uint8_t)sprite.skew;         /* 1..15: ste_blit_sprite takes shifted sprites only */
    uint16_t out = (uint16_t)(groups + 1), first = (uint16_t)(ALL_BITS >> skew), last = (uint16_t)~first;
    int16_t to_yinc = (int16_t)(SCREEN_STRIDE - (out - 1) * GROUP_BYTES);
    int16_t mask_yinc = (int16_t)(groups * WORD_BYTES - (out - 1) * WORD_BYTES);
    int16_t source_yinc = (int16_t)(row_bytes - (out - 1) * GROUP_BYTES);
    for (int plane = 0; plane < PLANES; plane++) {
        uint8_t *to = sprite.dst + plane * WORD_BYTES;
        sprite_pass(mask, WORD_BYTES, mask_yinc, to, GROUP_BYTES, to_yinc, out, rows, OP_NOT_S_AND_D, skew, first, last);
        sprite_pass(sprite.src + plane * WORD_BYTES, GROUP_BYTES, source_yinc, to, GROUP_BYTES, to_yinc, out, rows, OP_OR,
                    skew, first, last);
    }
    return 0;
}

/* at start-up on a machine with a blitter */
void ste_blit_alloc(void)
{
    mask = (uint16_t *)ste_buffer((MASK_WORDS + 1) * WORD_BYTES);   /* + the word a shifted pass reads past the last row */
}

/* blit_sprite by the blitter: rows last_row + 1 of last_group + 1 groups, the C's `shift` (the source shifted left by
 * it, its carry into the next group: the pixels right by (16 - shift) & 15), source_skip bytes after each row; only a
 * transparent sprite, shifted, of SPRITE_MIN_WORDS or more, without side clip masks (left and right all ones). 1 when
 * done */
int ste_blit_sprite(uint8_t *dst, const uint8_t *src, int16_t shift, int16_t last_group, int16_t last_row, int opaque,
                    uint16_t left, uint16_t right, int16_t source_skip)
{
    uint16_t groups = (uint16_t)(last_group + 1), rows = (uint16_t)(last_row + 1);
    uint32_t words = (uint32_t)groups * rows;
    if (!ste_blitter_free() || !mask || opaque || !shift || words < SPRITE_MIN_WORDS || words > MASK_WORDS || left != ALL_BITS
        || right != ALL_BITS || source_skip < 0 || (((uintptr_t)src | (uintptr_t)dst) & 1))
        return 0;
    sprite.src = src;
    sprite.dst = dst;
    sprite.groups = groups;
    sprite.rows = rows;
    sprite.skip = (uint16_t)source_skip;
    sprite.skew = (uint16_t)((PIXEL_GROUP - shift) & SKEW_BITS);
    tos_supexec((uint32_t)(uintptr_t)sprite_sv);
#ifdef FMP_STE_SELFTEST
    ste_selftest_blits++;
#endif
    return 1;
}

/* `bytes` (even) from src to dst by the blitter, when it is free and the two do not overlap (the 68000's copy reads a
 * chunk before writing it; the blitter a word): 1 when done */
int ste_blit_copy(const uint8_t *src, uint8_t *dst, uint32_t bytes)
{
    uintptr_t from = (uintptr_t)src, to = (uintptr_t)dst;
    if (!ste_blitter_free() || ((from | to | bytes) & 1) || (from < to + bytes && to < from + bytes))
        return 0;
    job.src = src;
    job.dst = dst;
    job.words = bytes / WORD_BYTES;
    tos_supexec((uint32_t)(uintptr_t)copy_sv);
    return 1;
}

/* a rectangle of whole groups (the planes together) from src to dst, each with its own row stride */
static struct {
    const uint8_t *src;
    uint8_t *dst;
    uint16_t src_stride, dst_stride, groups, rows;
} rect;

/* (supervisor) */
static int32_t rect_sv(void)
{
    uint16_t words = (uint16_t)(rect.groups * GROUP_BYTES / WORD_BYTES);
    sprite_pass(rect.src, WORD_BYTES, (int16_t)(rect.src_stride - (words - 1) * WORD_BYTES), rect.dst, WORD_BYTES,
                (int16_t)(rect.dst_stride - (words - 1) * WORD_BYTES), words, rect.rows, OP_SOURCE, 0, ALL_BITS, ALL_BITS);
    return 0;
}

/* `rows` rows of `groups` groups from src (src_stride bytes a row) to dst (dst_stride): 1 when the blitter did it */
int ste_blit_rect(const uint8_t *src, uint16_t src_stride, uint8_t *dst, uint16_t dst_stride, uint16_t groups,
                  uint16_t rows)
{
    if (!ste_blitter_free() || !groups || !rows || (((uintptr_t)src | (uintptr_t)dst) & 1))
        return 0;
    rect.src = src;
    rect.dst = dst;
    rect.src_stride = src_stride;
    rect.dst_stride = dst_stride;
    rect.groups = groups;
    rect.rows = rows;
    tos_supexec((uint32_t)(uintptr_t)rect_sv);
    return 1;
}

/* the smooth scroll's window (src/map_buffer.c's map_buffer_slide), always onto a screen (SCREEN_ROW_BYTES, not the
 * drawing target's stride, include/gfx.h): the view's 20 groups of each screen row from a
 * wrapping source row `skew` pixels past a group's start */
#define VIEW_GROUPS         (SCREEN_ROW_BYTES / GROUP_BYTES)
#define FXSR                0x80                 /* SKEW: a first source word read before the first destination word */
static struct {
    const uint8_t *source;
    uint8_t *dst;
    uint16_t row_bytes, groups, from, skew, rows;
} window;

/* (supervisor) each plane in one or two passes. Destination word j is the 32 bits of source words from + j and
 * from + j + 1 shifted right by 16 - skew: the blitter's skew with a first extra read (FXSR). Where the source row
 * wraps (its last group's pixels followed by its first's), the word that straddles the seam (seam) is made by two
 * passes under complementary end masks: the first pass up to it (its last word's extra read past the row's end kept
 * out: the high 16 - skew bits only), the second from the row's group 0 without the extra read (its first word's low
 * skew bits only: they come from group 0's high bits, the rest of the register being spill) */
static int32_t window_sv(void)
{
    if (!window.skew) {                          /* aligned: the planes together, in one or two runs */
        uint16_t first = window.groups - window.from < VIEW_GROUPS ? (uint16_t)(window.groups - window.from) : VIEW_GROUPS;
        const uint8_t *from = window.source + window.from * GROUP_BYTES;
        for (uint16_t at = 0, groups = first; at < VIEW_GROUPS; at = (uint16_t)(at + groups), groups = (uint16_t)(VIEW_GROUPS - first)) {
            uint16_t words = (uint16_t)(groups * GROUP_BYTES / WORD_BYTES);
            sprite_pass(at ? window.source : from, WORD_BYTES, (int16_t)(window.row_bytes - (words - 1) * WORD_BYTES),
                        window.dst + at * GROUP_BYTES, WORD_BYTES, (int16_t)(SCREEN_ROW_BYTES - (words - 1) * WORD_BYTES), words,
                        window.rows, OP_SOURCE, 0, ALL_BITS, ALL_BITS);
        }
        return 0;
    }
    uint16_t skew = window.skew, keep_high = (uint16_t)(ALL_BITS << skew), last = VIEW_GROUPS - 1;
    uint16_t seam = (uint16_t)(window.groups - 1 - window.from);   /* the destination word holding the source's last group */
    uint8_t shift = (uint8_t)(PIXEL_GROUP - skew);
    for (int plane = 0; plane < PLANES; plane++) {
        const uint8_t *source = window.source + plane * WORD_BYTES;
        uint8_t *dst = window.dst + plane * WORD_BYTES;
        uint16_t words = seam < VIEW_GROUPS ? (uint16_t)(seam + 1) : VIEW_GROUPS;
        uint16_t end = seam < VIEW_GROUPS ? keep_high : ALL_BITS;
        sprite_pass(source + window.from * GROUP_BYTES, GROUP_BYTES, (int16_t)(window.row_bytes - words * GROUP_BYTES), dst,
                    GROUP_BYTES, (int16_t)(SCREEN_ROW_BYTES - (words - 1) * GROUP_BYTES), words, window.rows, OP_SOURCE,
                    (uint8_t)(FXSR | shift), words == 1 ? end : ALL_BITS, end);
        if (seam >= VIEW_GROUPS)
            continue;
        words = (uint16_t)(last - seam + 1);
        sprite_pass(source, GROUP_BYTES, (int16_t)(window.row_bytes - (words - 1) * GROUP_BYTES), dst + seam * GROUP_BYTES,
                    GROUP_BYTES, (int16_t)(SCREEN_ROW_BYTES - (words - 1) * GROUP_BYTES), words, window.rows, OP_SOURCE, shift,
                    (uint16_t)~keep_high, ALL_BITS);
    }
    return 0;
}

/* `rows` screen rows at dst (SCREEN_ROW_BYTES apart) from the rows at `source` (`row_bytes` apart, `groups` groups
 * each, wrapping: a row's last group followed by its first), each the source row's pixels from `skew` (0..15) past
 * the start of its group `from`. 1 when the blitter did it, 0 when the caller must (the blitter not free) */
int ste_blit_window(const uint8_t *source, uint16_t row_bytes, uint16_t groups, uint16_t from, uint16_t skew, uint16_t rows,
                    uint8_t *dst)
{
    if (!ste_blitter_free() || !rows || skew >= PIXEL_GROUP || groups <= VIEW_GROUPS || from >= groups)
        return 0;
    window.source = source;
    window.dst = dst;
    window.row_bytes = row_bytes;
    window.groups = groups;
    window.from = from;
    window.skew = skew;
    window.rows = rows;
    tos_supexec((uint32_t)(uintptr_t)window_sv);
    return 1;
}

#if defined(FMP_STE_SELFTEST) || defined(FMP_MAP_SELFTEST)
/* the test builds' reference for ste_blit_window, the same arguments: each destination word the 32 bits of source
 * words from + j and from + j + 1 (wrapping) shifted, in C */
void ste_window_c(const uint8_t *source, uint16_t row_bytes, uint16_t groups, uint16_t from, uint16_t skew, uint16_t rows,
                  uint8_t *dst)
{
    for (uint16_t row = 0; row < rows; row++, source += row_bytes, dst += SCREEN_ROW_BYTES)
        for (uint16_t group = 0; group < VIEW_GROUPS; group++)
            for (int plane = 0; plane < PLANES; plane++) {
                const uint8_t *here = source + ((from + group) % groups) * GROUP_BYTES + plane * WORD_BYTES;
                const uint8_t *next = source + ((from + group + 1) % groups) * GROUP_BYTES + plane * WORD_BYTES;
                uint32_t bits = (uint32_t)*(const uint16_t *)here << PIXEL_GROUP | *(const uint16_t *)next;
                *(uint16_t *)(dst + group * GROUP_BYTES + plane * WORD_BYTES) = (uint16_t)(bits >> (PIXEL_GROUP - skew));
            }
}
#endif

#ifdef FMP_STE_SELFTEST
/* THE SELF-TEST (a test build only: release.py --ste-selftest; atari/release/blit_check.py reads its answer). The
 * blitter's sprites against the 68000's, through the game's own draw_sprite: two screen-sized buffers filled with the
 * same pseudo-random bytes, the same sprites drawn into each -- every shift (x from 0 to 47), one to three groups,
 * one to fifty rows, transparent and opaque, and some across the window's edges (the 68000's cases: a side clip) --
 * once with the blitter on and once off, then the buffers compared. ste_selftest_result: 0 not run, 1 identical,
 * else 2 + the first differing byte's offset. */
#include "text.h"                                /* SCREEN_PIXELS */

#define TEST_SCREEN_BYTES   32000
#define TEST_GROUPS_MAX     3
#define TEST_ROWS_MAX       50                   /* a one-group sprite reaches SPRITE_MIN_WORDS from 48 rows */
#define TEST_BANK_BYTES     (4 + 2 + BENCH_GROUPS_MAX * PLANES * WORD_BYTES * BENCH_ROWS_MAX)
#define TEST_SHIFTS         48                   /* x from 0 on: every shift, three times */
#define TEST_EDGE_X         (-24)                /* a sprite across the left edge, and ... */
#define TEST_RIGHT_EDGE_X   300                  /* ... one across the right */
#define SEED                0x2468ace1u

/* THE BENCHMARK (the same test build): each workload timed with the blitter on and off, in _hz_200 ticks (200 Hz),
 * before the game runs (quiet interrupts, the same work each time): ste_bench_ticks[workload][0 blitter, 1 68000] */
#define BENCH_GROUPS_MAX    4
#define BENCH_ROWS_MAX      40
enum bench { BENCH_COPY, BENCH_TILE, BENCH_ICON, BENCH_ICON_SHIFTED, BENCH_BIG_SHIFTED, BENCH_32_SHIFTED, BENCH_48_SHIFTED,
             BENCH_32_ALIGNED, BENCH_COUNT };
#define BENCH_COPIES        40                   /* full screens */
#define BENCH_TILE_ROUNDS   6                    /* ... of a 9 x 6 field of aligned tiles */
#define BENCH_TILE_STEP     32
#define BENCH_ICONS         3000                 /* 16 x 16 sprites, a unit icon's size */
#define BENCH_ICON_ROWS     16
#define BENCH_BIG           300                  /* 4 groups x 40 rows, shifted: an intro-sized sprite */
#define BENCH_COLUMNS       18                   /* icon positions: 18 across ... */
#define BENCH_ICON_STEP     16
volatile uint32_t ste_bench_ticks[BENCH_COUNT][2];

volatile uint32_t ste_selftest_result;
volatile uint32_t ste_selftest_blits;            /* the sprites the blitter drew (the test must not pass on none) */
static uint32_t random_state;

static uint16_t next_random(void)
{
    random_state = random_state * 1103515245u + 12345u;
    return (uint16_t)(random_state >> 16);
}

/* the sprite (groups, rows) in the one-entry bank: random plane words, about a third of the pixels transparent */
static void make_sprite(uint8_t *bank, uint16_t groups, uint16_t rows)
{
    wr32(bank, 4);
    bank[4] = (uint8_t)groups;
    bank[5] = (uint8_t)rows;
    uint16_t *word = (uint16_t *)(bank + 6);
    for (uint32_t n = 0; n < (uint32_t)groups * PLANES * rows; n++)
        word[n] = (uint16_t)(next_random() & next_random());   /* a quarter of each plane set: a third transparent */
}

/* every test sprite into `screen` */
static void draw_tests(uint8_t *screen, uint8_t *bank)
{
    random_state = SEED;
    for (uint16_t groups = 1; groups <= TEST_GROUPS_MAX; groups++)
        for (uint16_t rows = 1; rows <= TEST_ROWS_MAX; rows += 6)
            for (int opaque = 0; opaque < 2; opaque++) {
                make_sprite(bank, groups, rows);
                int16_t index = opaque ? (int16_t)SPRITE_OPAQUE : 0;
                for (int16_t x = 0; x < TEST_SHIFTS; x++)
                    draw_sprite(index, (int16_t)(x * 5 + groups), (int16_t)(rows + x * 3), screen, bank);
                draw_sprite(index, TEST_EDGE_X, 10, screen, bank);
                draw_sprite(index, TEST_RIGHT_EDGE_X, 40, screen, bank);
            }
}

static uint32_t ticks(void)
{
    return tos_hz_200();
}

/* one workload's drawing into `screen` */
static void bench_run(enum bench workload, uint8_t *screen, uint8_t *other, uint8_t *bank)
{
    switch (workload) {
    case BENCH_COPY:
        for (int n = 0; n < BENCH_COPIES; n++)
            copy_32000_bytes(other, screen);
        break;
    case BENCH_TILE:
        for (int n = 0; n < BENCH_TILE_ROUNDS; n++)
            for (int16_t y = 0; y + TILE_ROWS <= SCREEN_ROWS; y = (int16_t)(y + BENCH_TILE_STEP))
                for (int16_t x = 0; x + 2 * PIXEL_GROUP <= SCREEN_PIXELS; x = (int16_t)(x + BENCH_TILE_STEP))
                    draw_tile32_aligned(0, x, y, screen, bank);
        break;
    case BENCH_ICON:
    case BENCH_ICON_SHIFTED:
        for (int n = 0; n < BENCH_ICONS; n++)
            draw_sprite(0, (int16_t)((n % BENCH_COLUMNS) * BENCH_ICON_STEP + (workload == BENCH_ICON_SHIFTED ? 5 : 0)),
                        (int16_t)((n / BENCH_COLUMNS) % (SCREEN_ROWS - BENCH_ICON_ROWS)), screen, bank);
        break;
    case BENCH_BIG_SHIFTED:
    case BENCH_32_SHIFTED:
    case BENCH_48_SHIFTED:
    case BENCH_32_ALIGNED:
        for (int n = 0; n < BENCH_BIG; n++)
            draw_sprite(0, (int16_t)(workload == BENCH_32_ALIGNED ? (n % 12) * PIXEL_GROUP : n % 200 + 3),
                        (int16_t)(n % (SCREEN_ROWS - BENCH_ROWS_MAX)), screen, bank);
        break;
    default:
        break;
    }
}

static void bench(uint8_t *a, uint8_t *b, uint8_t *bank)
{
    static const uint8_t shapes[BENCH_COUNT][2] = {{1, 1}, {2, TILE_ROWS}, {1, BENCH_ICON_ROWS}, {1, BENCH_ICON_ROWS},
                                                  {BENCH_GROUPS_MAX, BENCH_ROWS_MAX}, {2, 32}, {3, 24}, {2, 32}};
    uint8_t enabled = ste_enabled;
    for (int workload = 0; workload < BENCH_COUNT; workload++) {
        random_state = SEED;
        make_sprite(bank, shapes[workload][0], shapes[workload][1]);
        for (int cpu = 0; cpu < 2; cpu++) {
            ste_enabled = (uint8_t)(cpu ? enabled & ~STE_BLITTER : enabled | STE_BLITTER);
            uint32_t start = ticks();
            bench_run((enum bench)workload, a, b, bank);
            ste_bench_ticks[workload][cpu] = ticks() - start;
        }
    }
    ste_enabled = enabled;
}

/* THE WINDOW'S TEST: ste_blit_window against the same shift in C, from a wrapping source of random bytes (WINDOW_GROUPS
 * groups, the terrain buffer's width) into a screen of random bytes: every first group (each place of the seam) and
 * every skew, WINDOW_ROWS rows; then full-height windows (sliced passes) at a few. The whole screen compared, so a
 * write outside the rows shows too. ste_selftest_window_result: 1 identical, 2 + the first differing byte's offset,
 * WINDOW_REFUSED when the blitter took none; ste_selftest_windows the windows compared */
#define WINDOW_GROUPS       32
#define WINDOW_ROW_BYTES    (WINDOW_GROUPS * GROUP_BYTES)
#define WINDOW_SOURCE_ROWS  (TEST_SCREEN_BYTES / WINDOW_ROW_BYTES)   /* 125 rows of a test screen's bytes */
#define WINDOW_REFUSED      0xffffffffu          /* ste_selftest_window_result: the blitter did not take a window */
#define WINDOW_ROWS         3
#define WINDOW_TALL_ROWS    120                  /* several slices */
_Static_assert(WINDOW_TALL_ROWS <= WINDOW_SOURCE_ROWS, "the source's rows");
volatile uint32_t ste_selftest_window_result, ste_selftest_windows;

/* one window both ways, the screens compared: 0 when identical, else window_tests' answer */
static uint32_t window_case(const uint8_t *source, uint8_t *a, uint8_t *b, uint16_t from, uint16_t skew, uint16_t rows,
                            uint16_t at_row)
{
    uint32_t at = (uint32_t)at_row * SCREEN_ROW_BYTES;
    if (!ste_blit_window(source, WINDOW_ROW_BYTES, WINDOW_GROUPS, from, skew, rows, a + at))
        return WINDOW_REFUSED;
    ste_window_c(source, WINDOW_ROW_BYTES, WINDOW_GROUPS, from, skew, rows, b + at);
    ste_selftest_windows++;
    for (uint32_t n = 0; n < TEST_SCREEN_BYTES; n++)
        if (a[n] != b[n])
            return 2 + n;
    return 0;
}

static uint32_t window_tests(const uint8_t *source, uint8_t *a, uint8_t *b)
{
    static const uint8_t tall_from[] = {0, 11, 12, 13, 20, 31}, tall_skew[] = {0, 1, 8, 15};
    for (uint32_t n = 0; n < TEST_SCREEN_BYTES; n++)
        a[n] = b[n] = (uint8_t)next_random();
    for (uint16_t from = 0; from < WINDOW_GROUPS; from++)
        for (uint16_t skew = 0; skew < PIXEL_GROUP; skew++) {
            uint32_t result = window_case(source, a, b, from, skew, WINDOW_ROWS, (uint16_t)(from + skew));
            if (result)
                return result;
        }
    for (unsigned f = 0; f < sizeof tall_from; f++)
        for (unsigned k = 0; k < sizeof tall_skew; k++) {
            uint32_t result = window_case(source, a, b, tall_from[f], tall_skew[k], WINDOW_TALL_ROWS, (uint16_t)(f * 9 + k));
            if (result)
                return result;
        }
    return 1;
}

void ste_selftest(void)
{
    uint8_t *a = (uint8_t *)(uintptr_t)tos_malloc(TEST_SCREEN_BYTES);
    uint8_t *b = (uint8_t *)(uintptr_t)tos_malloc(TEST_SCREEN_BYTES);
    uint8_t *bank = (uint8_t *)(uintptr_t)tos_malloc(TEST_BANK_BYTES);
    if (!a || !b || !bank || !(ste_present & STE_BLITTER))
        return;
    random_state = SEED;
    for (uint32_t n = 0; n < TEST_SCREEN_BYTES; n++)
        a[n] = b[n] = (uint8_t)next_random();
    set_clip_rows(0, SCREEN_ROWS - 1);
    set_clip_x(0, SCREEN_PIXELS - 1);
    uint8_t enabled = ste_enabled;
    ste_enabled = (uint8_t)(enabled | STE_BLITTER);
    draw_tests(a, bank);
    ste_enabled = (uint8_t)(enabled & ~STE_BLITTER);
    draw_tests(b, bank);
    ste_enabled = enabled;
    uint32_t n = 0;
    while (n < TEST_SCREEN_BYTES && a[n] == b[n])
        n++;
    ste_selftest_result = n == TEST_SCREEN_BYTES ? 1 : 2 + n;
    uint8_t *source = (uint8_t *)(uintptr_t)tos_malloc(TEST_SCREEN_BYTES);
    if (source) {                                /* the window's test, the blitter on */
        for (uint32_t k = 0; k < TEST_SCREEN_BYTES; k++)
            source[k] = (uint8_t)next_random();
        ste_enabled = (uint8_t)(enabled | STE_BLITTER);
        ste_selftest_window_result = window_tests(source, a, b);
        ste_enabled = enabled;
        tos_mfree((uint32_t)(uintptr_t)source);
    }
    bench(a, b, bank);
    tos_mfree((uint32_t)(uintptr_t)bank);
    tos_mfree((uint32_t)(uintptr_t)b);
    tos_mfree((uint32_t)(uintptr_t)a);
}
#endif
#endif
