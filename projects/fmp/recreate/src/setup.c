/* The player set-up screen, native (batch 148): its tables, the computer opponents' names and its state pinned where the
 * original keeps them. Verified on target by atari/splice/test_splice.py (gen_players.py and the set-up batches). */
#include <stddef.h>

#include "machine.h"
#include "gfx.h"
#include "crt0.h"
#include "players.h"
#include "panels.h"
#include "misc.h"
#include "tos.h"
#include "cursor.h"
#include "ikbd.h"
#include "screen.h"
#include "menu.h"
#include "text.h"
#include "turn.h"
#include "sched.h"
#include "board_view.h"
#include "fmp_at.h"
#include "desktop.h"

/* the computer opponents' names, in TEXT between two functions, and the table of them in DATA */
FMP_AT(0x19638) static const char name_iron_guts[] = "IRON GUTS MORLA";
FMP_AT(0x19648) static const char name_wonder[] = "WONDER NATHALIE";
FMP_AT(0x19658) static const char name_captain[] = "CAPTAIN'BROCARD";
FMP_AT(0x19668) static const char name_rebel[] = "REBEL FRANK";
FMP_AT(0x19674) static const char name_astro[] = "ASTRO KILLER";
FMP_AT(0x19681) static const char name_computerminator[] = "COMPUTERMINATOR";
FMP_AT(0x19691) static const char name_calvin[] = "CALVIN ROBOT INC";
FMP_AT(0x196a2) static const char name_delirium[] = "DELIRIUM GALAXY";
FMP_AT(0x196b2) static const char name_heywood[] = "HEYWOOD CLARKE";
FMP_AT(0x196c1) static const char name_derec[] = "DEREC CONSORTIUM";
FMP_AT(0x196d2) static const char name_cheater[] = "CHEATER HIJACKER";
FMP_AT(0x196e3) static const char name_black_star[] = "BLACK STAR";
FMP_AT(0x2963c) const char *const computer_names[COMPUTER_NAME_COUNT] = {
    name_iron_guts, name_wonder, name_captain, name_rebel, name_astro, name_computerminator,
    name_calvin, name_delirium, name_heywood, name_derec, name_cheater, name_black_star,
};
FMP_AT(0x29c5a) const int16_t chosen_emblem_x[SETUP_SLOTS] = {16, 64, 112, 160};
FMP_AT(0x29c62) const int16_t chosen_emblem_y[SETUP_SLOTS] = {32, 32, 32, 32};
FMP_AT(0x29c6a) const int16_t emblem_choice_x[EMBLEM_CHOICES] = {16, 64, 112, 160, 16, 64};
FMP_AT(0x29c76) const int16_t emblem_choice_y[EMBLEM_CHOICES] = {80, 80, 80, 80, 120, 120};
FMP_AT(0x29c82) const int16_t setup_buttons[SETUP_BUTTON_ENTRIES][RECT_ENTRY_WORDS] = {
    {0, 16, 48, 80, 112},    {1, 64, 96, 80, 112},    {2, 112, 144, 80, 112},  {3, 160, 192, 80, 112},
    {4, 16, 48, 120, 152},   {5, 64, 96, 120, 152},   {6, 16, 48, 32, 64},     {7, 64, 96, 32, 64},
    {8, 112, 144, 32, 64},   {9, 160, 192, 32, 64},   {10, 16, 48, 160, 192},  {11, 64, 96, 160, 192},
    {12, 112, 144, 120, 152}, {13, 160, 192, 120, 192}, {14, 32, 152, 12, 28}, {15, 112, 144, 160, 192},
    {RECT_NONE, 0, 0, 0, 0},
};
FMP_AT(0x29d2c) const int16_t time_hand_dx[TIME_HAND_ENTRIES] = {0, 6, 8, 9, 8, 6, 0, -6, -8, -9};
FMP_AT(0x29d40) const int16_t time_hand_dy[TIME_HAND_ENTRIES] = {0, -8, -6, 0, 6, 8, 9, 8, 6, 0};
FMP_AT(0x2bad8) int16_t player_slot_used[SETUP_SLOTS];
FMP_AT(0x2bae0) int16_t setup_slot;
FMP_AT(0x2bae2) int16_t setup_icons_first;
FMP_AT(0x2bae4) uint8_t *emblem_choice_sprites;

/* $1E0C2: num_players = the setup slots in use */
void count_players(void)
{
    int16_t players = 0;
    for (int slot = 0; slot < SETUP_SLOTS; slot++)
        if (player_slot_used[slot])
            players++;
    num_players = players;
}

/* $1E07A: width x height x 4 words and 2 more (the header and one word past it; the count is a word: it wraps as the
 * original's does, and 0 copies nothing) */
void copy_sprite(const uint8_t *src, uint8_t *dst)
{
    uint16_t words = (uint16_t)((uint16_t)((uint32_t)src[0] * src[1] << 2) + SPRITE_EXTRA_WORDS);
    for (; words; words--, src += 2, dst += 2)
        wr16(dst, be16(src));
}

/* $1DF78: the six emblem choices from `first`, each at its (emblem_choice_x, _y) */
void draw_setup_icons(int16_t first)
{
    for (int16_t emblem = first; emblem < (int16_t)(first + EMBLEM_CHOICES); emblem++) {
        int16_t choice = (int16_t)(emblem - first);
        draw_sprite(emblem, emblem_choice_x[choice], emblem_choice_y[choice], screen_back, emblem_choice_sprites);
    }
}

/* $1DFCE: the emblem of each used player slot at its (chosen_emblem_x, _y) */
void draw_chosen_emblems(void)
{
    for (int16_t slot = 0; slot < SETUP_SLOTS; slot++)
        if (player_slot_used[slot])
            draw_sprite(slot, chosen_emblem_x[slot], chosen_emblem_y[slot], screen_back, emblem_sprites);
}

/* a player's 32-byte name, slot 0..3 (player slot + 1) */
static char *slot_name(int16_t slot)
{
    return player_names[(int16_t)(slot + 1)];
}

/* $1E024: the computer opponent `kind` takes player slot `slot`: its emblem sprite copied into the slot's
 * (copy_sprite between the two banks' entries), its name into the slot's 32-byte name */
void pick_computer_opponent(int16_t kind, int16_t slot)
{
    uint8_t *dst = pak_entry(emblem_sprites, slot);
    copy_sprite(pak_entry(emblem_choice_sprites, kind), dst);
    crt_strcpy(slot_name(slot), computer_names[kind]);
}

/* $1E0F0: the used set-up slots moved to the front -- name, emblem and computer kind with each -- the rest
 * marked unused; then 100 swaps of two random slots below num_players (Random modulo the count, signed) */
void compact_player_slots(void)
{
    int16_t to = 0;
    for (int16_t from = 0; from < SETUP_SLOTS; from++) {
        if (!player_slot_used[from])
            continue;
        crt_memmove((const uint8_t *)slot_name(from), (uint8_t *)slot_name(to), PLAYER_NAME_BYTES);
        uint8_t *to_emblem = pak_entry(emblem_sprites, to);
        crt_memmove(pak_entry(emblem_sprites, from), to_emblem, SLOT_EMBLEM_BYTES);
        player_is_computer[to + 1] = player_is_computer[from + 1];
        player_slot_used[to] = player_slot_used[from];
        to++;
    }
    for (; to < SETUP_SLOTS; to++)
        player_slot_used[to] = 0;
    for (int16_t shuffle = 0; shuffle < SLOT_SHUFFLES; shuffle++) {
        int16_t a = (int16_t)(xbios_random() % num_players);
        int16_t b = (int16_t)(xbios_random() % num_players);
        if (a == b)
            continue;
        crt_memswap((uint8_t *)&player_is_computer[a + 1], (uint8_t *)&player_is_computer[b + 1], sizeof player_is_computer[0]);
        crt_memswap((uint8_t *)slot_name(a), (uint8_t *)slot_name(b), PLAYER_NAME_BYTES);
        uint8_t *second = pak_entry(emblem_sprites, b);
        crt_memswap(pak_entry(emblem_sprites, a), second, SLOT_EMBLEM_SWAP_BYTES);
    }
}

/* a frame round the emblem cell at (x, y) */
static void frame_cell(int16_t x, int16_t y, int16_t colour)
{
    draw_rect((int16_t)(x - 1), (int16_t)(y - 1), (int16_t)(x + SETUP_CELL_FRAME), (int16_t)(y + SETUP_CELL_FRAME), colour);
}

/* player_setup_screen's files, buttons and waits */
#define SETUP_PAK           "select3.pak"        /* the original's strings at $1DD8A, $1DD96, $1DDA3, in TEXT */
#define EMBLEM_CHOICES_FILE "emblemes.spr"
#define NAME_BLANK          "                    "   /* twenty spaces: the name rubbed out before it is typed again */
#define SETUP_PICK_LAST     5                    /* setup_buttons' ids: 0-5 the six emblems shown */
#define SETUP_SLOT_FIRST    6                    /* 6-9: the four slots */
#define SETUP_SLOT_LAST     9
#define SETUP_HUMANS        10                   /* the stock emblems' page */
#define SETUP_COMPUTERS     11                   /* the computer opponents' page */
#define SETUP_EMBLEM_FILE   12                   /* an emblem file (choose_emblem_file) */
#define SETUP_DONE          13
#define SETUP_NAME          14
#define SETUP_TIME          15                   /* the turn time, 1-9 minutes round */
#define SETUP_NO_KEY        (-1)                 /* a key that is none of these: polled again at once */
#define SETUP_CURSOR_SHAPE  1
#define SETUP_COMPUTER_ICONS 6                   /* setup_icons_first on the computers' page: emblemes.spr's second six */
#define EMBLEM_BANK_HEADER  0x10                 /* the slots' bank: four entry offsets, then the entries */
#define SETUP_TIME_DEFAULT  3
#define SETUP_TIME_MAX      9
#define SETUP_TIME_MIN      1
#define SETUP_PLAYERS_MIN   2                    /* SETUP_DONE leaves with at least this many slots used */
#define NAME_EDIT_BYTES     0x32                 /* the frame's copy of the name being typed */
#define NAME_PROMPT_X       0x20
#define NAME_Y              12
#define NAME_FIELD_COL      5
#define NAME_FIELD_LEN      16
#define SETUP_LEAVE_FRAMES  1000                 /* the last picture: Vsyncs until a press, at most */
#define SETUP_INPUT_PC      0x1d95cu             /* the loop's mouse_buttons read (last_key's follows in the pass) */
#define SETUP_RELEASE_PC    0x1dd16u             /* after a redraw: buttons and key released */
#define SETUP_LEFT_PC       0x1dd3au             /* the last picture: the buttons released... */
#define SETUP_LEAVE_PC      0x1dd44u             /* ...then a press or SETUP_LEAVE_FRAMES */

/* the button a key stands for: keypad 4-6, + and 1-2 the six emblems, 7-9 and - the slots, 3 an emblem file, 0 the
 * other page, . the turn time, F1 the name, Esc, Enter or Control done; else SETUP_NO_KEY */
static int16_t setup_key_button(uint8_t key, int16_t computers)
{
    switch (key) {
    case SCANCODE_KEYPAD_4:     return 0;
    case SCANCODE_KEYPAD_5:     return 1;
    case SCANCODE_KEYPAD_6:     return 2;
    case SCANCODE_KEYPAD_PLUS:  return 3;
    case SCANCODE_KEYPAD_1:     return 4;
    case SCANCODE_KEYPAD_2:     return 5;
    case SCANCODE_KEYPAD_7:     return SETUP_SLOT_FIRST;
    case SCANCODE_KEYPAD_8:     return SETUP_SLOT_FIRST + 1;
    case SCANCODE_KEYPAD_9:     return SETUP_SLOT_FIRST + 2;
    case SCANCODE_KEYPAD_MINUS: return SETUP_SLOT_FIRST + 3;
    case SCANCODE_KEYPAD_3:     return SETUP_EMBLEM_FILE;
    case SCANCODE_KEYPAD_0:     return computers == 1 ? SETUP_HUMANS : SETUP_COMPUTERS;
    case SCANCODE_KEYPAD_DOT:   return SETUP_TIME;
    case SCANCODE_F1:           return SETUP_NAME;
    case SCANCODE_ESC:
    case SCANCODE_ENTER:
    case SCANCODE_CONTROL:      return SETUP_DONE;
    }
    return SETUP_NO_KEY;
}

/* the slot's player is marked used */
static void use_slot(int16_t slot)
{
    player_slot_used[slot] = 1;
}

/* SETUP_EMBLEM_FILE: an emblem file chosen (choose_emblem_file), its sprite copied into the slot's and its name taken;
 * on the computers' page a slot not yet a computer becomes one of a random kind */
static void take_emblem_file(int16_t slot, int16_t computers)
{
    if (choose_emblem_file() < 0)
        return;
    uint8_t *dst = pak_entry(emblem_sprites, slot);
    copy_sprite(pak_entry(emblem_file_buffer, 0), dst);
    use_slot(slot);
    int16_t *kind = &player_is_computer[slot + 1];
    if (computers && !*kind)
        *kind = (int16_t)(xbios_random() % (PLAYER_KINDS - 1) + 1);
    crt_memmove(emblem_file_buffer + EMBLEM_FILE_NAME, (uint8_t *)slot_name(slot), PLAYER_NAME_BYTES);
}

/* SETUP_NAME: the used slot's name typed again on the front screen (input_text_field, from the old one) */
static int edit_slot_name(int16_t slot)
{
    if (!player_slot_used[slot])
        return 0;
    char name[NAME_EDIT_BYTES];
    uint16_t no_args[GPRINTF_LONG_ARG / 2];       /* the blank reads none: an address to hand gprintf */
    crt_strcpy(name, slot_name(slot));
    set_mouse_hidden(1);
    gprintf(NAME_PROMPT_X, NAME_Y, screen_front, NAME_BLANK, no_args);
    uint8_t *back = screen_back;
    screen_back = screen_front;
    input_text_field(name, NAME_FIELD_COL, NAME_Y, NAME_FIELD_LEN);   /* given up or not, the text is kept */
    crt_strcpy(slot_name(slot), name);
    screen_back = back;
    set_mouse_hidden(0);
    xbios_vsync();
    return 1;
}

/* mouse_buttons and last_key both up, polled at `site` (the buttons' read; the key's follows in the pass); 0 when the
 * kit's cap ran out */
static int input_up(uint32_t site)
{
    uint16_t buttons;
    while (sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), site, &buttons))
        if (!(buttons >> 8) && !last_key)
            return 1;
    return 0;
}

/* $1D81E: the player set-up screen: select3.pak unpacked and shown (colour 0 black), emblemes.spr loaded, the slots'
 * emblem bank cleared, every slot unused and human, the turn time 3. Each pass reads the input: a left click on a
 * button (find_rect_at), else a key (setup_key_button; any other polled again at once). A button picks one of the
 * page's six emblems for the slot (pick_computer_opponent; a computer of that kind on the computers' page), chooses
 * a slot (choosing it again frees it), turns the page, takes an emblem file, renames the slot, steps the turn time
 * (9 back to 1), or is done: with two players or more the used slots are compacted (unless Control was the key) and
 * the loop ends. Every button (a click off them too) draws two random numbers; once one has redrawn the screen
 * every later one does so again and waits for the input released -- the flag is never set back, nor set before the
 * first (the original leaves the word unset: 0 under the harness). Last every player framed, the buttons released,
 * a press or 1000 frames, the blocks freed and the turn countdown set from the turn time. */
void player_setup_screen(void)
{
    int16_t compact = 1, computers = 0, redraw = 0;
    set_mouse_cursor_shape(SETUP_CURSOR_SHAPE, NULL);
    unpack_pak_screen(SETUP_PAK);
    emblem_file_buffer = (uint8_t *)(uintptr_t)gemdos_malloc(EMBLEM_FILE_BYTES);
#ifndef FMP_PINNED
    /* A FIX OF THE ORIGINAL, in the release build only (the pinned builds keep the original's behaviour, which the
     * differential compares): a cancelled emblem file (choose_emblem_file answers 0 for a cancel as for a load) still
     * copies the buffer's sprite into the slot, and the Malloc'd block is never filled before. Its width x height
     * bytes, whatever memory held, sized the copy: up to 128 KB over the program from the slots' 0x820-byte bank, which
     * froze the set-up screen with the pointer gone (STATUS.md "The emblem dialog's freeze"). Cleared, a cancel copies
     * an empty sprite, as the original does on fresh memory. */
    crt_memset(emblem_file_buffer, EMBLEM_FILE_BYTES, 0);
#endif
    emblem_choice_sprites = load_file(EMBLEM_CHOICES_FILE, NULL);
    crt_memset(emblem_sprites, EMBLEM_BANK_BYTES, 0);
    for (uint32_t slot = 0; slot < SETUP_SLOTS; slot++)
        wr32(emblem_sprites + 4 * slot, EMBLEM_BANK_HEADER + slot * SLOT_EMBLEM_BYTES);
    wr32(emblem_file_buffer, EMBLEM_FILE_FIRST);
    setup_icons_first = 0;
    setup_slot = 0;
    time_limit = SETUP_TIME_DEFAULT;
    wr16(pak_screen_buffer + PAK_SCREEN_PALETTE, 0);
    xbios_setpalette(pak_screen_buffer + PAK_SCREEN_PALETTE);
    xbios_vsync();
    copy_32000_bytes(pak_screen_buffer + PAK_SCREEN_PIXELS, screen_front);
    draw_setup_screen(setup_slot, computers, 0);
    for (int16_t slot = 0; slot < SETUP_SLOTS; slot++) {
        player_slot_used[slot] = 0;
        player_is_computer[slot + 1] = 0;
    }
    for (int choosing = 1; choosing;) {
        uint16_t buttons;
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), SETUP_INPUT_PC, &buttons))
            return;
        int16_t button;
        if ((buttons >> 8) == SELECT_LEFT) {
            button = find_rect_at(mouse_x, mouse_y, setup_buttons[0]);
        } else {
            uint8_t key = last_key;
#ifndef FMP_PINNED
            if (quit_key(key)) {                 /* the release's way out (src/desktop.c) */
                ask_quit();
                continue;
            }
#endif
            if (key == SCANCODE_CONTROL)
                compact = 0;
            button = setup_key_button(key, computers);
            if (button == SETUP_NO_KEY)
                continue;
        }
        int16_t slot = setup_slot;
        if (button >= 0 && button <= SETUP_PICK_LAST) {
            pick_computer_opponent((int16_t)(button + setup_icons_first), slot);
            use_slot(slot);
            player_is_computer[slot + 1] = computers ? (int16_t)(button + 1) : 0;
            redraw = 1;
        } else if (button >= SETUP_SLOT_FIRST && button <= SETUP_SLOT_LAST) {
            if (button - SETUP_SLOT_FIRST == slot)
                player_slot_used[slot] = 0;
            setup_slot = (int16_t)(button - SETUP_SLOT_FIRST);
            redraw = 1;
        } else if (button == SETUP_HUMANS || button == SETUP_COMPUTERS) {
            computers = button == SETUP_COMPUTERS;
            setup_icons_first = computers ? SETUP_COMPUTER_ICONS : 0;
            redraw = 1;
        } else if (button == SETUP_EMBLEM_FILE) {
            take_emblem_file(slot, computers);
            redraw = 1;
        } else if (button == SETUP_DONE) {
            count_players();
            if (num_players >= SETUP_PLAYERS_MIN) {
                if (compact)
                    compact_player_slots();
                choosing = 0;
            }
        } else if (button == SETUP_NAME) {
            if (edit_slot_name(slot))
                redraw = 1;
        } else if (button == SETUP_TIME) {
            int16_t minutes = (int16_t)(time_limit + 1);
            time_limit = minutes > SETUP_TIME_MAX ? SETUP_TIME_MIN : minutes;
            redraw = 1;
        }
        xbios_random();
        random16();
        if (redraw == 1) {
            draw_setup_screen(setup_slot, computers, 0);
            if (!input_up(SETUP_RELEASE_PC))
                return;
        }
    }
    draw_setup_screen(setup_slot, computers, 1);
    uint16_t buttons;
    do
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), SETUP_LEFT_PC, &buttons))
            return;
    while (buttons >> 8);
    for (int16_t frame = 0; frame < SETUP_LEAVE_FRAMES; frame++) {
        if (!sched_poll16(LOW_MEMORY, ADDRESS_OF(&mouse_buttons), SETUP_LEAVE_PC, &buttons))
            return;
        if ((buttons >> 8) || last_key)
            break;
        xbios_vsync();
    }
    gemdos_mfree(emblem_file_buffer);
    gemdos_mfree(emblem_choice_sprites);
    turn_countdown = (int32_t)time_limit * TICKS_PER_MINUTE;
}

/* $1DDB8: the set-up screen on the unpacked .PAK picture: the icons and chosen emblems, a frame round `slot`'s
 * emblem and round the human or computer button (`computer`), the turn time's clock hand, then either every
 * player's emblem framed in its colour (`all_framed`) or the slot's name; screens swapped */
void draw_setup_screen(int16_t slot, int16_t computer, int16_t all_framed)
{
    set_mouse_hidden(1);
    copy_32000_bytes(pak_screen_buffer + PAK_PICTURE_OFFSET, screen_back);
    draw_setup_icons(setup_icons_first);
    draw_chosen_emblems();
    frame_cell(chosen_emblem_x[slot], chosen_emblem_y[slot], SETUP_FRAME_COLOUR);
    frame_cell(computer ? SETUP_COMPUTER_X : SETUP_HUMAN_X, SETUP_KIND_Y, SETUP_FRAME_COLOUR);
    set_text_colours(SETUP_TEXT_INK, SETUP_TEXT_PAPER);
    text_opaque = (int16_t)TEXT_OPAQUE_ON;
    draw_line(SETUP_CLOCK_X, SETUP_CLOCK_Y, (int16_t)(time_hand_dx[time_limit] + SETUP_CLOCK_X), (int16_t)(time_hand_dy[time_limit] + SETUP_CLOCK_Y), 0);
    if (all_framed) {
        for (int16_t player = 1; player <= num_players; player++)
            frame_cell(chosen_emblem_x[player - 1], chosen_emblem_y[player - 1], player_colours[player]);
    } else if (player_slot_used[slot]) {
        draw_file_title(player_names[(int16_t)(slot + 1)]);
    }
    swap_screens();
    set_mouse_hidden(0);
    xbios_vsync();
}
