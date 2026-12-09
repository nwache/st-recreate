/* setup module helpers, verified against the original by test/test_catalog.py (gen_players.py). */
#include "machine.h"
#include "gfx.h"
#include "crt0.h"
#include "players.h"
#include "panels.h"
#include "misc.h"
#include "tos.h"
#include "cursor.h"
#include "screen.h"
#include "menu.h"
#include "text.h"
#include "turn.h"
#include "frame.h"
#include "sched.h"
#include "board_view.h"

/* $1E0C2: num_players = the setup slots in use */
void count_players(uint8_t *image)
{
    int16_t players = 0;
    for (int slot = 0; slot < SETUP_SLOTS; slot++)
        if (be16(image + PLAYER_SLOT_USED + 2u * (uint32_t)slot))
            players++;
    wr16(image + NUM_PLAYERS, (uint16_t)players);
}

/* $1E07A: width x height x 4 words and 2 more (the header and one word past it; the count is a word: it wraps as the
 * original's does, and 0 copies nothing) */
void copy_sprite(uint8_t *image, uint32_t src, uint32_t dst)
{
    uint16_t words = (uint16_t)((uint16_t)((uint32_t)image[src] * image[src + 1] << 2) + SPRITE_EXTRA_WORDS);
    for (; words; words--, src += 2, dst += 2)
        wr16(image + dst, be16(image + src));
}

/* $1DF78: the six emblem choices from `first`, each at its (EMBLEM_CHOICE_X, _Y) */
void draw_setup_icons(uint8_t *image, int16_t first)
{
    for (int16_t emblem = first; emblem < (int16_t)(first + EMBLEM_CHOICES); emblem++) {
        uint32_t slot = 2u * (uint32_t)(int32_t)(int16_t)(emblem - first);
        draw_back_sprite(image, emblem, (int16_t)be16(image + EMBLEM_CHOICE_X + slot), (int16_t)be16(image + EMBLEM_CHOICE_Y + slot),
                         EMBLEM_CHOICE_SPRITES);
    }
}

/* $1DFCE: the emblem of each used player slot at its (CHOSEN_EMBLEM_X, _Y) */
void draw_chosen_emblems(uint8_t *image)
{
    for (uint32_t slot = 0; slot < SETUP_SLOTS; slot++)
        if (be16(image + PLAYER_SLOT_USED + 2 * slot))
            draw_back_sprite(image, (int16_t)slot, (int16_t)be16(image + CHOSEN_EMBLEM_X + 2 * slot),
                             (int16_t)be16(image + CHOSEN_EMBLEM_Y + 2 * slot), EMBLEM_SPRITES);
}

/* $1E024: the computer opponent `kind` takes player slot `slot`: its emblem sprite copied into the slot's
 * (copy_sprite between the two banks' entries), its name into the slot's 32-byte name */
void pick_computer_opponent(uint8_t *image, int16_t kind, int16_t slot)
{
    uint32_t dst = pak_entry(image, be32(image + EMBLEM_SPRITES), slot);
    copy_sprite(image, pak_entry(image, be32(image + EMBLEM_CHOICE_SPRITES), kind), dst);
    uint32_t name = PLAYER_NAMES + (uint32_t)((int32_t)(int16_t)(slot + 1) << PLAYER_NAME_SHIFT);
    crt_strcpy((char *)(image + name), (const char *)(image + be32(image + (COMPUTER_NAMES + (uint32_t)((int32_t)kind << 2)))));
}

/* a player's 32-byte name, slot 0..3 (player slot + 1) */
static uint32_t slot_name(int16_t slot)
{
    return PLAYER_NAMES + (uint32_t)((int32_t)(int16_t)(slot + 1) << PLAYER_NAME_SHIFT);
}

/* $1E0F0: the used set-up slots moved to the front -- name, emblem and computer kind with each -- the rest
 * marked unused; then 100 swaps of two random slots below NUM_PLAYERS (Random modulo the count, signed) */
void compact_player_slots(uint8_t *image)
{
    int16_t to = 0;
    for (int16_t from = 0; from < SETUP_SLOTS; from++) {
        if (!be16(image + PLAYER_SLOT_USED + 2u * (uint32_t)from))
            continue;
        crt_memmove(image + slot_name(from), image + slot_name(to), PLAYER_NAME_BYTES);
        uint32_t bank = be32(image + EMBLEM_SPRITES);
        uint32_t to_emblem = pak_entry(image, bank, to);
        crt_memmove(image + pak_entry(image, bank, from), image + to_emblem, SLOT_EMBLEM_BYTES);
        wr16(image + PLAYER_KIND + 2u * (uint32_t)(to + 1), be16(image + PLAYER_KIND + 2u * (uint32_t)(from + 1)));
        wr16(image + PLAYER_SLOT_USED + 2u * (uint32_t)to, be16(image + PLAYER_SLOT_USED + 2u * (uint32_t)from));
        to++;
    }
    for (; to < SETUP_SLOTS; to++)
        wr16(image + PLAYER_SLOT_USED + 2u * (uint32_t)to, 0);
    for (int16_t shuffle = 0; shuffle < SLOT_SHUFFLES; shuffle++) {
        int16_t players = (int16_t)be16(image + NUM_PLAYERS);
        int16_t a = (int16_t)(xbios_random(image) % players);
        players = (int16_t)be16(image + NUM_PLAYERS);
        int16_t b = (int16_t)(xbios_random(image) % players);
        if (a == b)
            continue;
        crt_memswap(image + (PLAYER_KIND + 2u * (uint32_t)(a + 1)), image + (PLAYER_KIND + 2u * (uint32_t)(b + 1)), 2);
        crt_memswap(image + slot_name(a), image + slot_name(b), PLAYER_NAME_BYTES);
        uint32_t bank = be32(image + EMBLEM_SPRITES);
        uint32_t second = pak_entry(image, bank, b);
        crt_memswap(image + pak_entry(image, bank, a), image + second, SLOT_EMBLEM_SWAP_BYTES);
    }
}

/* a frame round the emblem cell at (x, y) */
static void frame_cell(uint8_t *image, int16_t x, int16_t y, int16_t colour)
{
    draw_rect(image, (int16_t)(x - 1), (int16_t)(y - 1), (int16_t)(x + SETUP_CELL_FRAME), (int16_t)(y + SETUP_CELL_FRAME), colour);
}

/* player_setup_screen's files, buttons and waits */
#define SETUP_PAK           FMP_ADDR(0x1dd8au)   /* "select3.pak", in TEXT */
#define EMBLEM_CHOICES_FILE FMP_ADDR(0x1dd96u)   /* "emblemes.spr" */
#define NAME_BLANK          FMP_ADDR(0x1dda3u)   /* twenty spaces: the name rubbed out before it is typed again */
#define SETUP_BUTTONS       FMP_ADDR(0x29c82u)   /* find_rect_at table: the screen's buttons, ids as below */
#define SETUP_PICK_LAST     5                    /* buttons 0-5: the six emblems shown */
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
#define SETUP_COMPUTER_ICONS 6                   /* SETUP_ICONS_FIRST on the computers' page: emblemes.spr's second six */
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
#define SETUP_INPUT_PC      0x1d95cu             /* the loop's MOUSE_BUTTONS read (LAST_KEY's follows in the pass) */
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

/* the slot's player is marked used (PLAYER_SLOT_USED) */
static void use_slot(uint8_t *image, int16_t slot)
{
    wr16(image + PLAYER_SLOT_USED + 2u * (uint32_t)(int32_t)slot, 1);
}

static uint32_t slot_kind(int16_t slot)
{
    return PLAYER_KIND + 2u * (uint32_t)(int32_t)(int16_t)(slot + 1);
}

/* SETUP_EMBLEM_FILE: an emblem file chosen (choose_emblem_file), its sprite copied into the slot's and its name taken;
 * on the computers' page a slot not yet a computer becomes one of a random kind */
static void take_emblem_file(uint8_t *image, int16_t slot, int16_t computers)
{
    if (choose_emblem_file(image) < 0)
        return;
    uint32_t dst = pak_entry(image, be32(image + EMBLEM_SPRITES), slot);
    copy_sprite(image, pak_entry(image, be32(image + EMBLEM_FILE_BUFFER), 0), dst);
    use_slot(image, slot);
    if (computers && !be16(image + slot_kind(slot)))
        wr16(image + slot_kind(slot), (uint16_t)(xbios_random(image) % (PLAYER_KINDS - 1) + 1));
    crt_memmove(image + (be32(image + EMBLEM_FILE_BUFFER) + EMBLEM_FILE_NAME), image + slot_name(slot), PLAYER_NAME_BYTES);
}

/* SETUP_NAME: the used slot's name typed again on the front screen (input_text_field, from the old one) */
static int edit_slot_name(uint8_t *image, int16_t slot)
{
    if (!be16(image + PLAYER_SLOT_USED + 2u * (uint32_t)(int32_t)slot))
        return 0;
    FRAME_ARRAY(name, NAME_EDIT_BYTES);
    FRAME_ARRAY(no_args, GPRINTF_LONG_ARG);       /* the blank reads none: an address to hand gprintf */
    crt_strcpy((char *)(image + name), (const char *)(image + slot_name(slot)));
    set_mouse_hidden(image, 1);
    gprintf(image, NAME_PROMPT_X, NAME_Y, be32(image + SCREEN_FRONT_PTR), NAME_BLANK, no_args);
    uint32_t back = be32(image + SCREEN_BACK_PTR);
    wr32(image + SCREEN_BACK_PTR, be32(image + SCREEN_FRONT_PTR));
    input_text_field(image, name, NAME_FIELD_COL, NAME_Y, NAME_FIELD_LEN);   /* given up or not, the text is kept */
    crt_strcpy((char *)(image + slot_name(slot)), (const char *)(image + name));
    wr32(image + SCREEN_BACK_PTR, back);
    set_mouse_hidden(image, 0);
    xbios_vsync(image);
    return 1;
}

/* MOUSE_BUTTONS and LAST_KEY both up, polled at `site` (the buttons' read; the key's follows in the pass); 0 when the
 * kit's cap ran out */
static int input_up(uint8_t *image, uint32_t site)
{
    uint16_t buttons;
    while (sched_poll16(image, MOUSE_BUTTONS, site, &buttons))
        if (!(buttons >> 8) && !image[LAST_KEY])
            return 1;
    return 0;
}

/* $1D81E: the player set-up screen: select3.pak unpacked and shown (colour 0 black), emblemes.spr loaded, the slots'
 * emblem bank cleared, every slot unused and human, the turn time 3. Each pass reads the input: a right click on a
 * button (find_rect_at), else a key (setup_key_button; any other polled again at once). A button picks one of the
 * page's six emblems for the slot (pick_computer_opponent; a computer of that kind on the computers' page), chooses
 * a slot (choosing it again frees it), turns the page, takes an emblem file, renames the slot, steps the turn time
 * (9 back to 1), or is done: with two players or more the used slots are compacted (unless Control was the key) and
 * the loop ends. Every button (a click off them too) draws two random numbers; once one has redrawn the screen
 * every later one does so again and waits for the input released -- the flag is never set back, nor set before the
 * first (the original leaves the word unset: 0 under the harness). Last every player framed, the buttons released,
 * a press or 1000 frames, the blocks freed and the turn countdown set from the turn time. */
void player_setup_screen(uint8_t *image)
{
    int16_t compact = 1, computers = 0, redraw = 0;
    set_mouse_cursor_shape(image, SETUP_CURSOR_SHAPE, 0);
    unpack_pak_screen(image, SETUP_PAK);
    wr32(image + EMBLEM_FILE_BUFFER, (uint32_t)gemdos_malloc(image, EMBLEM_FILE_BYTES));
    wr32(image + EMBLEM_CHOICE_SPRITES, (uint32_t)load_file(image, EMBLEM_CHOICES_FILE, 0));
    crt_memset(image + be32(image + EMBLEM_SPRITES), EMBLEM_BANK_BYTES, 0);
    for (uint32_t slot = 0; slot < SETUP_SLOTS; slot++)
        wr32(image + be32(image + EMBLEM_SPRITES) + 4 * slot, EMBLEM_BANK_HEADER + slot * SLOT_EMBLEM_BYTES);
    wr32(image + be32(image + EMBLEM_FILE_BUFFER), EMBLEM_FILE_FIRST);
    wr16(image + SETUP_ICONS_FIRST, 0);
    wr16(image + SETUP_SLOT, 0);
    wr16(image + TIME_LIMIT, SETUP_TIME_DEFAULT);
    wr16(image + be32(image + PAK_SCREEN_BUFFER) + PAK_SCREEN_PALETTE, 0);
    xbios_setpalette(image, be32(image + PAK_SCREEN_BUFFER) + PAK_SCREEN_PALETTE);
    xbios_vsync(image);
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER) + PAK_SCREEN_PIXELS, be32(image + SCREEN_FRONT_PTR));
    draw_setup_screen(image, (int16_t)be16(image + SETUP_SLOT), computers, 0);
    for (int16_t slot = 0; slot < SETUP_SLOTS; slot++) {
        wr16(image + PLAYER_SLOT_USED + 2u * (uint32_t)slot, 0);
        wr16(image + slot_kind(slot), 0);
    }
    for (int choosing = 1; choosing;) {
        uint16_t buttons;
        if (!sched_poll16(image, MOUSE_BUTTONS, SETUP_INPUT_PC, &buttons))
            return;
        int16_t button;
        if ((buttons >> 8) == SELECT_RIGHT) {
            button = find_rect_at(image, (int16_t)be16(image + MOUSE_X), (int16_t)be16(image + MOUSE_Y), SETUP_BUTTONS);
        } else {
            uint8_t key = image[LAST_KEY];
            if (key == SCANCODE_CONTROL)
                compact = 0;
            button = setup_key_button(key, computers);
            if (button == SETUP_NO_KEY)
                continue;
        }
        int16_t slot = (int16_t)be16(image + SETUP_SLOT);
        if (button >= 0 && button <= SETUP_PICK_LAST) {
            pick_computer_opponent(image, (int16_t)(button + (int16_t)be16(image + SETUP_ICONS_FIRST)), slot);
            use_slot(image, slot);
            wr16(image + slot_kind(slot), computers ? (uint16_t)(button + 1) : 0);
            redraw = 1;
        } else if (button >= SETUP_SLOT_FIRST && button <= SETUP_SLOT_LAST) {
            if (button - SETUP_SLOT_FIRST == slot)
                wr16(image + PLAYER_SLOT_USED + 2u * (uint32_t)(int32_t)slot, 0);
            wr16(image + SETUP_SLOT, (uint16_t)(button - SETUP_SLOT_FIRST));
            redraw = 1;
        } else if (button == SETUP_HUMANS || button == SETUP_COMPUTERS) {
            computers = button == SETUP_COMPUTERS;
            wr16(image + SETUP_ICONS_FIRST, computers ? SETUP_COMPUTER_ICONS : 0);
            redraw = 1;
        } else if (button == SETUP_EMBLEM_FILE) {
            take_emblem_file(image, slot, computers);
            redraw = 1;
        } else if (button == SETUP_DONE) {
            count_players(image);
            if ((int16_t)be16(image + NUM_PLAYERS) >= SETUP_PLAYERS_MIN) {
                if (compact)
                    compact_player_slots(image);
                choosing = 0;
            }
        } else if (button == SETUP_NAME) {
            if (edit_slot_name(image, slot))
                redraw = 1;
        } else if (button == SETUP_TIME) {
            int16_t minutes = (int16_t)(be16(image + TIME_LIMIT) + 1);
            wr16(image + TIME_LIMIT, (uint16_t)(minutes > SETUP_TIME_MAX ? SETUP_TIME_MIN : minutes));
            redraw = 1;
        }
        xbios_random(image);
        random16();
        if (redraw == 1) {
            draw_setup_screen(image, (int16_t)be16(image + SETUP_SLOT), computers, 0);
            if (!input_up(image, SETUP_RELEASE_PC))
                return;
        }
    }
    draw_setup_screen(image, (int16_t)be16(image + SETUP_SLOT), computers, 1);
    uint16_t buttons;
    do
        if (!sched_poll16(image, MOUSE_BUTTONS, SETUP_LEFT_PC, &buttons))
            return;
    while (buttons >> 8);
    for (int16_t frame = 0; frame < SETUP_LEAVE_FRAMES; frame++) {
        if (!sched_poll16(image, MOUSE_BUTTONS, SETUP_LEAVE_PC, &buttons))
            return;
        if ((buttons >> 8) || image[LAST_KEY])
            break;
        xbios_vsync(image);
    }
    gemdos_mfree(image, be32(image + EMBLEM_FILE_BUFFER));
    gemdos_mfree(image, be32(image + EMBLEM_CHOICE_SPRITES));
    wr32(image + TURN_COUNTDOWN, (uint32_t)((int32_t)(int16_t)be16(image + TIME_LIMIT) * TICKS_PER_MINUTE));
}

/* $1DDB8: the set-up screen on the unpacked .PAK picture: the icons and chosen emblems, a frame round `slot`'s
 * emblem and round the human or computer button (`computer`), the turn time's clock hand, then either every
 * player's emblem framed in its colour (`all_framed`) or the slot's name; screens swapped */
void draw_setup_screen(uint8_t *image, int16_t slot, int16_t computer, int16_t all_framed)
{
    set_mouse_hidden(image, 1);
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER) + PAK_PICTURE_OFFSET, be32(image + SCREEN_BACK_PTR));
    draw_setup_icons(image, (int16_t)be16(image + SETUP_ICONS_FIRST));
    draw_chosen_emblems(image);
    frame_cell(image, (int16_t)be16(image + (CHOSEN_EMBLEM_X + (uint32_t)((int32_t)slot * 2))),
               (int16_t)be16(image + (CHOSEN_EMBLEM_Y + (uint32_t)((int32_t)slot * 2))), SETUP_FRAME_COLOUR);
    frame_cell(image, computer ? SETUP_COMPUTER_X : SETUP_HUMAN_X, SETUP_KIND_Y, SETUP_FRAME_COLOUR);
    set_text_colours(image, SETUP_TEXT_INK, SETUP_TEXT_PAPER);
    wr16(image + TEXT_OPAQUE, TEXT_OPAQUE_ON);
    uint32_t minutes = (uint32_t)((int32_t)(int16_t)be16(image + TIME_LIMIT) * 2);
    draw_line(image, SETUP_CLOCK_X, SETUP_CLOCK_Y, (int16_t)(be16(image + (TIME_HAND_DX + minutes)) + SETUP_CLOCK_X),
              (int16_t)(be16(image + (TIME_HAND_DY + minutes)) + SETUP_CLOCK_Y), 0);
    if (all_framed) {
        for (int16_t player = 1; player <= (int16_t)be16(image + NUM_PLAYERS); player++)
            frame_cell(image, (int16_t)be16(image + (CHOSEN_EMBLEM_X + (uint32_t)((int32_t)(player - 1) * 2))),
                       (int16_t)be16(image + (CHOSEN_EMBLEM_Y + (uint32_t)((int32_t)(player - 1) * 2))),
                       (int16_t)be16(image + (PLAYER_COLOURS + (uint32_t)((int32_t)player * 2))));
    } else if (be16(image + (PLAYER_SLOT_USED + (uint32_t)((int32_t)slot * 2)))) {
        draw_file_title(image, PLAYER_NAMES + (uint32_t)((int32_t)(int16_t)(slot + 1) * PLAYER_NAME_BYTES));
    }
    swap_screens();
    set_mouse_hidden(image, 0);
    xbios_vsync(image);
}
