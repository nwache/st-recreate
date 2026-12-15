/* The host check of src/map_buffer.c's portable C (the twins of its 68000 asm loops), built and run by
 * atari/release/test_map_buffer_host.py: map_buffer_view against draw_terrain's hexes drawn straight with the tile
 * routine's fixed masks, from a buffer of random bytes (rebuild does not clear a strip), both destinations, over random
 * walks (hex steps in six directions, jumps) on the normal, low and high tide maps, the hex overlay off and on.
 *
 *     map_buffer_host TILES MAPS      # TILES: TOUTSPR.PAK's first entry; MAPS: MAREE.PAK's first three, a board each
 *
 * Prints the views and the bytes that differ; exit status 0 when none does. The test links it with gfx.c's mask tables
 * and draw_tile32_rows, cut out of the file (gfx.c as a whole needs the target). */
#define _GNU_SOURCE                              /* mmap's MAP_32BIT */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "machine.h"
#include "gfx.h"
#include "panels.h"
#include "hex.h"
#include "text.h"                                /* SCREEN_PIXELS */
#include "map_buffer.h"

#define WALK_STEPS          400
#define JUMP_EVERY          11                   /* steps: a jump to anywhere, the rest one hex in one of six ways */
#define DIRECTIONS          8                    /* the step's draw: six moves (two of them diagonal), two stays */
#define MAPS                3
#define SCREEN_BYTES        (SCREEN_ROW_BYTES * SCREEN_ROWS)
#define TILE32_GROUPS       2
#define OVERLAY_BYTES       (SPRITE_INDEX_SCALE + TILE_HEADER_BYTES + TILE_ROWS * GROUP_BYTES)   /* one entry */
#define SEED                7

uint8_t *terrain_tiles, *hex_overlay_bank;
int16_t hex_overlay_on;

/* GEMDOS as map_buffer.c calls it: Malloc alone (the buffer), memory below 4 GB (the call returns a 32-bit address),
 * filled with random bytes */
int32_t fmp_gemdos(const uint16_t *frame, uint32_t words)
{
    (void)words;
    uint32_t size = ((uint32_t)frame[1] << 16) | frame[2];
    uint8_t *block = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (block == MAP_FAILED)
        return 0;
    for (uint32_t n = 0; n < size; n++)
        block[n] = (uint8_t)rand();
    return (int32_t)(uintptr_t)block;
}

/* Malloc(-1): plenty (tos.c's binding is the target's) */
int32_t gemdos_malloc_largest(void)
{
    return INT32_MAX;
}

/* the bits of the screen a tile row's group keeps (draw_tile32_aligned's and draw_tile16_aligned's masks) */
static uint32_t keep_for(int overlay, int row, int group)
{
    if (overlay)
        return tile16_masks[row];
    if (row < TILE32_MASKED_ROWS)
        return tile32_top_masks[row][group];
    if (row >= TILE_ROWS - TILE32_MASKED_ROWS)
        return tile32_bottom_masks[row - (TILE_ROWS - TILE32_MASKED_ROWS)][group];
    return 0;
}

/* draw_terrain's hexes from (first_col, first_row), each tile whole through its masks, clipped to the screen */
static void reference(const uint8_t *map, int first_col, int first_row, uint8_t *screen)
{
    memset(screen, 0, SCREEN_BYTES);
    for (int col = first_col, y = VIEW_TOP_Y; col < first_col + VIEW_COLUMNS; col++, y += VIEW_HEX_Y) {
        int rows = VIEW_ROWS_EVEN + (col & 1), x = col & 1 ? -VIEW_ODD_SHIFT : 0;
        for (int row = 0; row < rows; row++, x += VIEW_HEX_X)
            for (int overlay = 0; overlay <= hex_overlay_on; overlay++) {
                int groups = overlay ? 1 : TILE32_GROUPS;
                const uint8_t *source = overlay ? bank_entry(hex_overlay_bank, 0)
                                                : bank_entry(terrain_tiles, map[col * BOARD_ROWS + first_row + row]);
                source += TILE_HEADER_BYTES;
                for (int line = 0; line < TILE_ROWS; line++)
                    for (int group = 0; group < groups; group++, source += GROUP_BYTES) {
                        int group_x = x + PIXEL_GROUP * group, group_y = y + line;
                        if (group_x >= 0 && group_x < SCREEN_PIXELS && group_y >= 0 && group_y < SCREEN_ROWS)
                            tile_group(screen + group_y * SCREEN_ROW_BYTES + group_x / PIXEL_GROUP * GROUP_BYTES, source,
                                       keep_for(overlay, line, group));
                    }
            }
    }
}

static uint8_t *read_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file || fseek(file, 0, SEEK_END))
        exit(2);
    long size = ftell(file);
    rewind(file);
    uint8_t *bytes = malloc((size_t)size);
    if (!bytes || fread(bytes, 1, (size_t)size, file) != (size_t)size)
        exit(2);
    fclose(file);
    return bytes;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s TILES MAPS\n", argv[0]);
        return 2;
    }
    terrain_tiles = read_file(argv[1]);
    uint8_t *maps = read_file(argv[2]);
    srand(SEED);
    hex_overlay_bank = malloc(OVERLAY_BYTES);    /* one random tile, at offset SPRITE_INDEX_SCALE */
    wr32(hex_overlay_bank, SPRITE_INDEX_SCALE);
    for (int n = SPRITE_INDEX_SCALE; n < OVERLAY_BYTES; n++)
        hex_overlay_bank[n] = (uint8_t)rand();
    static uint8_t expected[SCREEN_BYTES], copy[SCREEN_BYTES], also[SCREEN_BYTES];
    long views = 0, bad = 0, first = -1;
    for (int m = 0; m < MAPS; m++)
        for (int on = 0; on < 2; on++) {
            const uint8_t *map = maps + m * BOARD_HEXES;
            hex_overlay_on = (int16_t)on;
            map_buffer_forget();
            int col = 0, row = 0;
            for (int step = 0; step < WALK_STEPS; step++) {
                if (step % JUMP_EVERY == 0) {
                    col = rand() % (VIEW_MAX_COL + 1);
                    row = rand() % (VIEW_MAX_ROW + 1);
                } else {
                    int way = rand() % DIRECTIONS;
                    int col_step = (way == 0) - (way == 1) + (way == 4) - (way == 5);
                    int row_step = (way == 2) - (way == 3) + (way == 4) - (way == 5);
                    if (col + col_step >= 0 && col + col_step <= VIEW_MAX_COL)
                        col += col_step;
                    if (row + row_step >= 0 && row + row_step <= VIEW_MAX_ROW)
                        row += row_step;
                }
                if (!map_buffer_view(map, (int16_t)col, (int16_t)row, copy, also)) {
                    puts("the buffer was not taken");
                    return 2;
                }
                reference(map, col, row, expected);
                for (int k = 0; k < SCREEN_BYTES; k++)
                    if (expected[k] != copy[k] || expected[k] != also[k]) {
                        if (first < 0)
                            first = views * SCREEN_BYTES + k;
                        bad++;
                    }
                views++;
            }
        }
    printf("%ld views, %ld bytes differ", views, bad);
    if (first >= 0)
        printf(" (first: view %ld, byte %ld)", first / SCREEN_BYTES, first % SCREEN_BYTES);
    printf("\n");
    return bad != 0;
}
