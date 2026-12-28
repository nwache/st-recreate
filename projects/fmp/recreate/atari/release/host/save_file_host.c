/* The save files' writes and the selector's list (src/disk.c transfer_game_file, src/emblem.c save_whole_file,
 * src/files.c list_save_files), cut out by atari/release/test_fixes_host.py, against stub GEMDOS calls.
 *
 *   "game" ROOM, "emblem" ROOM: a save on a disk with ROOM bytes free: Fwrite writes what fits and answers that count,
 *     as GEMDOS does on a full disk. Prints "result R, open handles H, deleted D";
 *   "load" ROOM: a game read from a file of ROOM bytes, the same line;
 *   "choose" BYTES PLAYERS TURN: the menu's load of a file of BYTES bytes that starts with those two words, then its parts
 *     moved into place. Prints "refused" or how many parts hold the file's bytes, the open handles, the blocks left;
 *   "list" FILES: a folder of FILES matches. Prints "count C, past the area P" (P: the bytes written past
 *     SAVE_NAMES_BYTES). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "machine.h"
#include "misc.h"
#include "tos.h"
#include "world_state.h"
#include "players.h"
#include "emblem.h"

#define HANDLE      7
#define GUARD_BYTES 4096
#define GUARD       0xa5
#define DTA_BYTES   44

/* what the cut code names besides GEMDOS */
int16_t num_players, turn_number, time_limit;
uint8_t tide_schedule[TIDE_SCHEDULE_TURNS];
int16_t player_astronef[MAX_PLAYERS + 1], player_turrets[MAX_PLAYERS + 1][TURRETS_PER_ASTRONEF], player_is_computer[MAX_PLAYERS + 1];
char player_names[MAX_PLAYERS + 1][PLAYER_NAME_BYTES];
uint8_t *emblem_sprites, *save_buffer;
static uint8_t full_screen[1 << 15];
uint8_t *pak_screen_buffer = full_screen;        /* the chosen game's place until restore_saved_game */
char fmp_splice_gemdos_fcreate[1], fmp_splice_gemdos_fopen[1], fmp_splice_gemdos_fread[1], fmp_splice_gemdos_fwrite[1];
unsigned char fmp_ghidra_zero[1];

static long room, files;
static int open_handles, deleted;
static uint8_t *dta;                             /* below 4 GB: Fgetdta's answer is 32 bits */

static int32_t moved(uint32_t count)
{
    long now = (long)count < room ? (long)count : room;
    room -= now;
    return (int32_t)now;
}

int32_t gemdos_fcreate(const char *name, int16_t attr) { (void)name; (void)attr; open_handles++; return HANDLE; }
int32_t gemdos_fopen(const char *name, int16_t mode) { (void)name; (void)mode; open_handles++; return HANDLE; }
int32_t gemdos_fclose(int16_t handle) { (void)handle; open_handles--; return 0; }
int32_t gemdos_fdelete(const char *name) { (void)name; deleted++; return 0; }
int32_t gemdos_fwrite(int16_t handle, const void *buffer, uint32_t count) { (void)handle; (void)buffer; return moved(count); }
static uint8_t *file_bytes;                      /* "choose": what the file holds */
int32_t gemdos_fread(int16_t handle, void *buffer, uint32_t count)
{
    (void)handle;
    int32_t now = moved(count);
    if (file_bytes)
        memcpy(buffer, file_bytes, (size_t)now);
    return now;
}

static int blocks;
int32_t gemdos_malloc(uint32_t bytes)
{
    static uint8_t block[1 << 16];               /* linked without PIE: below 4 GB */
    blocks++;
    return bytes <= sizeof block ? (int32_t)(uintptr_t)block : 0;
}
int32_t gemdos_mfree(const void *block) { (void)block; blocks--; return 0; }
void crt_memmove(const void *from, void *to, uint16_t count) { memmove(to, from, count); }
uint8_t *unpack_game_state(void) { return save_buffer; }
int32_t gemdos_fgetdta(void) { return (int32_t)(uintptr_t)dta; }
int32_t gemdos_fsnext(void) { return files-- > 0 ? 0 : -49; }
int32_t gemdos_fsfirst(const char *pattern, int16_t attr) { (void)pattern; (void)attr; return gemdos_fsnext(); }

static int list(void)
{
    static char names[SAVE_NAMES_BYTES + GUARD_BYTES];
    static uint8_t low[DTA_BYTES];               /* linked without PIE: below 4 GB */
    dta = low;
    strcpy((char *)dta + DTA_NAME, "ABCDEFGH.FUL");
    memset(names, GUARD, sizeof names);
    int count = list_save_files(0, "*.FUL", names), past = 0;
    for (int n = SAVE_NAMES_BYTES; n < (int)sizeof names; n++)
        past += (uint8_t)names[n] != GUARD;
    printf("count %d, past the area %d\n", count, past);
    return 0;
}

#ifndef FMP_PINNED
struct file_part { void *at; uint32_t bytes; };
const struct file_part *game_parts(void);
int read_game_file(const char *name);
void restore_saved_game(void);
#define GAME_PARTS 10

static int choose(int players, int turn)
{
    static uint8_t bytes[1 << 16];
    for (size_t n = 0; n < sizeof bytes; n++)
        bytes[n] = (uint8_t)(n * 7 + n / 251 + 1);   /* no two parts alike */
    bytes[0] = 0, bytes[1] = (uint8_t)players, bytes[2] = 0, bytes[3] = (uint8_t)turn;   /* the 68000's words */
    file_bytes = bytes;
    int right = 0;
    if (read_game_file("A.FUL")) {
        restore_saved_game();
        const uint8_t *from = bytes;
        for (const struct file_part *part = game_parts(); part < game_parts() + GAME_PARTS; from += part->bytes, part++)
            right += !memcmp(part->at, from, part->bytes);
        printf("read, parts right %d of %d", right, GAME_PARTS);
    } else {
        printf("refused");
    }
    printf(", open handles %d, blocks %d\n", open_handles, blocks);
    return 0;
}
#endif

int main(int argc, char **argv)
{
    if (argc < 3)
        return 2;
    room = files = atol(argv[2]);
    if (!strcmp(argv[1], "list"))
        return list();
    static uint8_t emblems[EMBLEM_BANK_BYTES], state[SAVE_BUFFER_BYTES];
    emblem_sprites = emblems, save_buffer = state;
#ifndef FMP_PINNED
    if (!strcmp(argv[1], "choose") && argc == 5)
        return choose(atoi(argv[3]), atoi(argv[4]));
#endif
    int32_t result = !strcmp(argv[1], "game") ? transfer_game_file("A.FUL", GEMDOS_FCREATE_ENTRY, GEMDOS_FWRITE_ENTRY)
                   : !strcmp(argv[1], "load") ? transfer_game_file("A.FUL", GEMDOS_FOPEN_ENTRY, GEMDOS_FREAD_ENTRY)
                                              : save_whole_file("A.EMB", emblems, EMBLEM_SAVE_BYTES);
    printf("result %d, open handles %d, deleted %d\n", (int)result, open_handles, deleted);
    return 0;
}
