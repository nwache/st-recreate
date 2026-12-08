/* Menu helpers, verified against the original by test/test_catalog.py (gen_menu.py). */
#include "machine.h"
#include "menu.h"
#include "gfx.h"
#include "misc.h"
#include "pak.h"
#include "tos.h"
#include "cursor.h"
#include "addrs.h"
#include "screen.h"
#include "frame.h"
#include "sprites.h"
#include "sound.h"
#include "players.h"
#include "scores.h"
#include "board_view.h"
#include "regs.h"

/* $171FE. Bounds are inclusive and compared signed (blt/bgt), like the original. */
int16_t find_rect_at(const uint8_t *image, int16_t x, int16_t y, uint32_t table)
{
    for (uint32_t entry = table; (int16_t)be16(image + entry + RECT_ID) >= 0; entry += RECT_ENTRY_BYTES) {
        const uint8_t *rect = image + entry;
        if (x >= (int16_t)be16(rect + RECT_X_MIN) && x <= (int16_t)be16(rect + RECT_X_MAX)
            && y >= (int16_t)be16(rect + RECT_Y_MIN) && y <= (int16_t)be16(rect + RECT_Y_MAX))
            return (int16_t)be16(rect + RECT_ID);
    }
    return RECT_NONE;
}

/* $115E0: thin the letters and digits -- clear GLYPH_BIT down every row, except T (row 1 only), Z and 1
 * (row 5 only) and I (untouched) */
void fixup_font_glyphs(uint8_t *image)
{
    uint32_t font = be32(image + TEXT_FONT_PTR);
    for (int16_t ch = 0; ch < FONT_LAST_CHAR; ch++) {
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')))
            continue;
        uint32_t glyph = font + (uint32_t)(int32_t)(int16_t)((ch - FONT_FIRST_CHAR) << GLYPH_SHIFT);
        if (ch == 'T')
            image[glyph + GLYPH_ROW_T_GAP] = 0;
        else if (ch == 'Z' || ch == '1')
            image[glyph + GLYPH_ROW_Z1_GAP] = 0;
        else if (ch != 'I')
            for (int row = 0; row < GLYPH_ROWS; row++)
                image[glyph + (uint32_t)row] &= (uint8_t)~GLYPH_BIT;
    }
}

/* a full-screen .PAK's file read into the back screen PAK_SCREEN_LOAD bytes in and decompressed into
 * PAK_SCREEN_BUFFER, the back screen's start as the tables (show_pak_screen, player_setup_screen) */
void unpack_pak_screen(uint8_t *image, uint32_t name)
{
    uint32_t screen = be32(image + SCREEN_BACK_PTR);
    load_file(image, name, screen + PAK_SCREEN_LOAD);
    decompress_pak_data(image + be32(image + SCREEN_BACK_PTR) + PAK_SCREEN_LOAD + PAK_FILE_HEADER,
                        image + be32(image + PAK_SCREEN_BUFFER), image + be32(image + SCREEN_BACK_PTR));
}

/* $118A8: a full-screen .PAK unpacked (unpack_pak_screen), its palette set and its pixels copied to the back screen */
void show_pak_screen(uint8_t *image, uint32_t name)
{
    unpack_pak_screen(image, name);
    xbios_setpalette(image, be32(image + PAK_SCREEN_BUFFER) + PAK_SCREEN_PALETTE);
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER) + PAK_SCREEN_PIXELS, be32(image + SCREEN_BACK_PTR));
}

/* $11B9A: MAIN_MENU_BUTTONS[button] outlined straight on the front screen (the back pointer swapped for it), the
 * cursor hidden and a vsync waited first */
void flash_menu_button(uint8_t *image, int16_t button)
{
    uint32_t rect = MAIN_MENU_BUTTONS + (uint32_t)((int32_t)button * RECT_ENTRY_BYTES);
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    uint32_t back = be32(image + SCREEN_BACK_PTR);
    wr32(image + SCREEN_BACK_PTR, be32(image + SCREEN_FRONT_PTR));
    int16_t x = (int16_t)be16(image + rect + RECT_X_MIN), y = (int16_t)be16(image + rect + RECT_Y_MIN);
    draw_rect(image, x, y, (int16_t)(x + MENU_FLASH_WIDTH), (int16_t)(y + MENU_FLASH_HEIGHT), MENU_FLASH_COLOUR);
    wr32(image + SCREEN_BACK_PTR, back);
    set_mouse_hidden(image, 0);
}

/* the keyboard layout's sprite (5 + KEYBOARD_REMAP) at the sixth button's top left, on `screen` */
static void draw_layout_button(uint8_t *image, uint32_t screen)
{
    uint32_t button = MAIN_MENU_BUTTONS + (uint32_t)(MENU_LAYOUT * RECT_ENTRY_BYTES);
    draw_sprite(image, (int16_t)(image[KEYBOARD_REMAP] + KEYBOARD_SPRITE_FIRST), (int16_t)be16(image + button + RECT_X_MIN),
                (int16_t)be16(image + button + RECT_Y_MIN), screen, be32(image + MENU_SPRITES));
}

/* $11828: the main menu -- ecran1.pak behind the buttons' sprites (sprite n at MAIN_MENU_BUTTONS[n]'s top left),
 * the keyboard layout's sprite on the sixth rectangle, then the screens swapped */
void draw_main_menu(uint8_t *image)
{
    show_pak_screen(image, MAIN_MENU_PAK);
    uint32_t button = MAIN_MENU_BUTTONS;
    for (int16_t index = 0; index < MAIN_MENU_BUTTON_SPRITES; index++, button += RECT_ENTRY_BYTES)
        draw_sprite(image, index, (int16_t)be16(image + button + RECT_X_MIN), (int16_t)be16(image + button + RECT_Y_MIN),
                    be32(image + SCREEN_BACK_PTR), be32(image + MENU_SPRITES));
    draw_layout_button(image, be32(image + SCREEN_BACK_PTR));
    swap_screens(image);
}

/* $11902: credits.pak shown until a press (wait_for_press) */
void show_credits(uint8_t *image)
{
    show_pak_screen(image, CREDITS_PAK);
    swap_screens(image);
    wait_for_press(image);
}

/* $11C34: KEYBOARD_REMAP set, then cleared when XBIOS Keytbl's unshifted table maps the A key's scancode position
 * ($10) to 'a' -- an AZERTY keyboard, the layout the game's keys are laid out for */
void detect_keyboard_layout(uint8_t *image)
{
    image[KEYBOARD_REMAP] = 1;
    uint32_t keytab = (uint32_t)tos_keytbl(image, KEYTBL_KEEP, KEYTBL_KEEP, KEYTBL_KEEP);
    if (image[be32(image + keytab) + AZERTY_PROBE_SCANCODE] == AZERTY_PROBE_CHAR)
        image[KEYBOARD_REMAP] = 0;
}

/* the menu picture (the full-screen buffer past its header) on the back screen */
static void intro_picture(uint8_t *image)
{
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER) + INTRO_PICTURE_OFFSET, be32(image + SCREEN_BACK_PTR));
}

/* $11960: the intro. The menu picture shown, the music loaded, maree3.son played with its pitch falling, and after 2 s
 * pondeuse's title rising from below the screen behind INTRO_TITLE_CLIP_Y, its stand fixed under it; the sample
 * waited out (0 back when the kit's cap ends the wait: the case is void). Then the music started and generic's sprite
 * scrolled up the screen's lower band over and over, a 2 s pause between passes, until a button or key is down; the
 * music unloaded. The front screen is saved into the full-screen buffer first, and the mouse is left hidden. */
void play_intro_sequence(uint8_t *image)
{
    FRAME_ARRAY(entries, INTRO_ENTRIES_BYTES);
    set_mouse_hidden(image, 1);
    xbios_vsync(image);
    intro_picture(image);
    swap_screens(image);
    load_music(image);
    uint32_t sample = (uint32_t)load_file(image, INTRO_SAMPLE_NAME, 0);
    uint32_t title_block = load_pak_resource(image, INTRO_TITLE_PAK, entries);
    uint32_t title = be32(image + entries);
    play_sample(image, sample, INTRO_SAMPLE_LENGTH, INTRO_SAMPLE_RATE, 1, INTRO_SAMPLE_REPEATS, 1, INTRO_SAMPLE_PITCH_STEP, 0);
    wait_2s(image);
    wr16(image + CLIP_Y_MAX, INTRO_TITLE_CLIP_Y);
    for (int16_t y = INTRO_TITLE_FROM_Y; y >= INTRO_TITLE_TO_Y; y--) {
        intro_picture(image);
        draw_sprite_bottom(image, 0, INTRO_TITLE_X, y, be32(image + SCREEN_BACK_PTR), title);
        draw_sprite_bottom(image, 1, INTRO_TITLE_X, INTRO_TITLE_BASE_Y, be32(image + SCREEN_BACK_PTR), title);
        swap_screens(image);
    }
    if (!sample_waited_out(image, INTRO_SAMPLE_WAIT_PC))
        return;
    wr16(image + CLIP_Y_MAX, INTRO_SCREEN_CLIP_Y);
    gemdos_mfree(image, title_block);
    gemdos_mfree(image, sample);
    start_music(image, MUSIC_STEPS);
    uint32_t loop_block = load_pak_resource(image, INTRO_LOOP_PAK, entries);
    uint32_t sprite = be32(image + entries);
    copy_32000_bytes(image, be32(image + SCREEN_FRONT_PTR), be32(image + PAK_SCREEN_BUFFER));
    copy_32000_bytes(image, be32(image + PAK_SCREEN_BUFFER), be32(image + SCREEN_BACK_PTR));
    wr16(image + CLIP_Y_MIN, INTRO_LOOP_CLIP_Y);
    for (int16_t y = INTRO_LOOP_FROM;;) {
        copy_160_byte_blocks(image, be32(image + PAK_SCREEN_BUFFER) + INTRO_BAND_OFFSET, be32(image + SCREEN_BACK_PTR) + INTRO_BAND_OFFSET,
                             INTRO_BAND_BLOCKS);
        draw_sprite(image, 0, INTRO_LOOP_X, (int16_t)(y >> 1), be32(image + SCREEN_BACK_PTR), sprite);
        draw_sprite_bottom(image, 1, INTRO_LOOP_X, INTRO_LOOP_BASE_Y, be32(image + SCREEN_BACK_PTR), sprite);
        swap_screens(image);
        if (image[MOUSE_BUTTONS] || image[LAST_KEY])
            break;
        if (--y <= INTRO_LOOP_TO) {
            y = INTRO_LOOP_FROM;
            wait_2s(image);
        }
    }
    unload_music(image);
    wr16(image + CLIP_Y_MIN, 0);
    gemdos_mfree(image, loop_block);
}

/* $1192A: the main menu's emblem editor -- the keyboard flag parked for the child (set_trap6_vector), then
 * Pexec(load and go, "emblemes.tos", empty command line, empty environment): EMBLEMES.TOS runs as a child of FULL.PRG
 * and its exit code comes back in d0 (main_menu does not use it) */
int32_t run_emblemes(uint8_t *image)
{
    set_trap6_vector(image);
    return tos_pexec(image, PEXEC_LOAD_GO, EMBLEMES_TOS, PEXEC_EMPTY_CMDLINE, PEXEC_EMPTY_ENV);
}

/* $11C1C: BIOS Setexc(TRAP6_VECTOR, KEYBOARD_REMAP) -- the layout flag parked in an unused exception vector, where the
 * child EMBLEMES.TOS reads it back (run_emblemes calls this before its Pexec); the old vector back (Setexc's d0) */
int32_t set_trap6_vector(uint8_t *image)
{
    return tos_setexc(image, TRAP6_VECTOR, image[KEYBOARD_REMAP]);
}

/* the choice a key picks: F1-F6 0-5, keypad 1-3 0-2 and keypad 4-6 3-5; -1 for any other key */
static int16_t menu_key_choice(uint8_t key)
{
    if (key >= SCANCODE_F1 && key < SCANCODE_F1 + MENU_CHOICES)
        return (int16_t)(key - SCANCODE_F1);
    if (key >= SCANCODE_KEYPAD_1 && key < SCANCODE_KEYPAD_1 + KEYPAD_ROW_KEYS)
        return (int16_t)(key - SCANCODE_KEYPAD_1 + MENU_INTRO_GAME);
    if (key >= SCANCODE_KEYPAD_4 && key < SCANCODE_KEYPAD_4 + KEYPAD_ROW_KEYS)
        return (int16_t)(key - SCANCODE_KEYPAD_4 + MENU_EMBLEMS);
    return RECT_NONE;
}

/* the menu's sprite bank freed, then the game started */
static void leave_menu(uint8_t *image, uint32_t block)
{
    gemdos_mfree(image, block);
    start_game(image);
}

/* $1165A: the main menu, for ever. The keyboard layout guessed, the menu's sprites loaded (icone.PAK) and the menu
 * drawn. Each pass: a choice from LAST_KEY (menu_key_choice), else -- poll_select_input answering 2, a right click or
 * Return / Enter -- the button under the pointer; a button chosen flashes. 0 the intro then a new game (INTRO_CHOSEN
 * set), 1 a new game, 2 the credits, 3 the emblem editor (run_emblemes), 4 a saved game (LOADING_SAVED_GAME), 5 the
 * keyboard layout toggled and its sprite redrawn on the front screen, then every button and key released. The game
 * disk is asked for before 0 and 2-4. The game never comes back (end_of_game halts); off target a case's stop in it, at
 * game_main's entry, does, and so does this (host only). The choice is the original's d6, which the game reads on
 * (the take-off marker's orientation, include/regs.h): a key's `moveq`, a click's `move.w`. */
static void main_menu_loop(uint8_t *image);

void main_menu(uint8_t *image)
{
    KEEPING_REG(fmp_regs.d6, main_menu_loop(image));   /* the original's movem */
}

static void main_menu_loop(uint8_t *image)
{
    FRAME_ARRAY(entries, MENU_PAK_ENTRIES_BYTES);
    clear_game_halted();
    detect_keyboard_layout(image);
    uint32_t block = load_pak_resource(image, MENU_ICONS_PAK, entries);
    wr32(image + MENU_SPRITES, be32(image + entries));
    draw_main_menu(image);
    set_mouse_hidden(image, 0);
    for (;;) {
        int16_t choice = menu_key_choice(image[LAST_KEY]);
        if (choice != RECT_NONE)
            fmp_regs.d6 = (uint32_t)(int32_t)choice;
        else {
            uint16_t pressed;
            if (!select_poll(image, &pressed))
                return;
            if (pressed != SELECT_RIGHT)
                continue;
            choice = find_rect_at(image, (int16_t)be16(image + MOUSE_X), (int16_t)be16(image + MOUSE_Y), MAIN_MENU_BUTTONS);
            reg_word(&fmp_regs.d6, choice);
        }
        if (choice >= 0)
            flash_menu_button(image, choice);
        switch (choice) {
        case MENU_INTRO_GAME:
            wr16(image + INTRO_CHOSEN, 1);
            gemdos_mfree(image, block);
            prompt_game_disk(image);
            play_intro_sequence(image);
            start_game(image);
            break;
        case MENU_NEW_GAME:
            wr16(image + INTRO_CHOSEN, 0);
            leave_menu(image, block);
            break;
        case MENU_CREDITS:
            prompt_game_disk(image);
            show_credits(image);
            draw_main_menu(image);
            break;
        case MENU_EMBLEMS:
            prompt_game_disk(image);
            run_emblemes(image);
            draw_main_menu(image);
            break;
        case MENU_LOAD_GAME:
            prompt_game_disk(image);
            wr16(image + LOADING_SAVED_GAME, 1);
            wr16(image + INTRO_CHOSEN, 0);
            leave_menu(image, block);
            break;
        case MENU_LAYOUT:
            image[KEYBOARD_REMAP] ^= 1;
            set_mouse_hidden(image, 1);
            xbios_vsync(image);
            draw_layout_button(image, be32(image + SCREEN_FRONT_PTR));
            set_mouse_hidden(image, 0);
            if (!input_released_polled(image))
                return;
            break;
        }
        if (game_halted())                       /* the game halted, or the case stopped in it (host only) */
            return;
    }
}
