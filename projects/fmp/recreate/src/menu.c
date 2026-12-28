/* menu module: the main menu, the intro, the credits and the hit rectangles, verified against the original on the
 * target (make test; gen_menu.py and the menu batches). Native (batch 145): the menu's buttons, sprite bank and flags,
 * the Pexec arguments and the font pointer are pinned (include/fmp_at.h). */
#include "machine.h"
#include "fmp_at.h"
#include "emblem.h"
#include "menu.h"
#include "gfx.h"
#include "misc.h"
#include "pak.h"
#include "tos.h"
#include "cursor.h"
#include "ikbd.h"
#include "addrs.h"
#include "screen.h"
#include "sprites.h"
#include "sound.h"
#include "players.h"
#include "scores.h"
#include "board_view.h"
#include "regs.h"
#include "text.h"
#include "desktop.h"
#include "start_memory.h"

FMP_AT(0x28eae) const int16_t main_menu_buttons[MENU_CHOICES + 1][RECT_ENTRY_WORDS] = {
    {0, 24, 56, 163, 193}, {1, 72, 104, 163, 193}, {2, 120, 152, 163, 193}, {3, 168, 200, 163, 193},
    {4, 216, 248, 163, 193}, {5, 264, 296, 163, 193}, {RECT_NONE, 0, 0, 0, 0},
};
/* Pexec's empty environment and command line, and the child's name: a declared call logs its argument words, so the
 * addresses are the original's */
FMP_AT(0x28ef4) const char pexec_empty_env[1];
FMP_AT(0x28ef5) const char pexec_empty_cmdline[1];
FMP_AT(0x11952) const char emblemes_tos[] = "emblemes.tos";
FMP_AT(0x295f2) int16_t loading_saved_game;
FMP_AT(0x2ab54) int16_t intro_chosen;
FMP_AT(0x2ae4c) uint8_t *menu_sprites;

/* the keyboard layout flag: the high byte of ikbd.c's keyboard_remap word (the 68000 is big-endian), which the menu
 * reads and writes as a byte */
static volatile uint8_t *remap_flag(void)
{
    return (volatile uint8_t *)&keyboard_remap;
}

/* $171FE. Bounds are inclusive and compared signed (blt/bgt), like the original. */
int16_t find_rect_at(int16_t x, int16_t y, const int16_t *table)
{
    for (const int16_t *rect = table; rect[RECT_ID_WORD] >= 0; rect += RECT_ENTRY_WORDS)
        if (x >= rect[RECT_X_MIN_WORD] && x <= rect[RECT_X_MAX_WORD] && y >= rect[RECT_Y_MIN_WORD] && y <= rect[RECT_Y_MAX_WORD])
            return rect[RECT_ID_WORD];
    return RECT_NONE;
}

/* $115E0: thin the letters and digits -- clear GLYPH_BIT down every row, except T (row 1 only), Z and 1 (row 5 only)
 * and I (untouched) */
void fixup_font_glyphs(void)
{
    uint8_t *font = text_font;
    for (int16_t ch = 0; ch < FONT_LAST_CHAR; ch++) {
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')))
            continue;
        uint8_t *glyph = font + (int16_t)((ch - FONT_FIRST_CHAR) << GLYPH_SHIFT);
        if (ch == 'T')
            glyph[GLYPH_ROW_T_GAP] = 0;
        else if (ch == 'Z' || ch == '1')
            glyph[GLYPH_ROW_Z1_GAP] = 0;
        else if (ch != 'I')
            for (int row = 0; row < GLYPH_ROWS; row++)
                glyph[row] &= (uint8_t)~GLYPH_BIT;
    }
}

/* a full-screen .PAK's file read into the back screen PAK_SCREEN_LOAD bytes in and decompressed into pak_screen_buffer,
 * the back screen's start as the tables (show_pak_screen, player_setup_screen) */
void unpack_pak_screen(const char *name)
{
    load_file(name, screen_back + PAK_SCREEN_LOAD);
    decompress_pak_data(screen_back + PAK_SCREEN_LOAD + PAK_FILE_HEADER, pak_screen_buffer, screen_back);
}

/* $118A8: a full-screen .PAK unpacked (unpack_pak_screen), its palette set and its pixels copied to the back screen */
void show_pak_screen(const char *name)
{
    unpack_pak_screen(name);
    xbios_setpalette(pak_screen_buffer + PAK_SCREEN_PALETTE);
    copy_32000_bytes(pak_screen_buffer + PAK_SCREEN_PIXELS, screen_back);
}

/* $11B9A: main_menu_buttons[button] outlined straight on the front screen (the back pointer swapped for it), the cursor
 * hidden and a vsync waited first */
void flash_menu_button(int16_t button)
{
    const int16_t *rect = main_menu_buttons[button];
    set_mouse_hidden(1);
    xbios_vsync();
    uint8_t *back = screen_back;
    screen_back = screen_front;
    int16_t x = rect[RECT_X_MIN_WORD], y = rect[RECT_Y_MIN_WORD];
    draw_rect(x, y, (int16_t)(x + MENU_FLASH_WIDTH), (int16_t)(y + MENU_FLASH_HEIGHT), MENU_FLASH_COLOUR);
    screen_back = back;
    set_mouse_hidden(0);
}

/* the keyboard layout's sprite (5 + the layout flag) at the sixth button's top left, on `screen` */
static void draw_layout_button(uint8_t *screen)
{
    const int16_t *button = main_menu_buttons[MENU_LAYOUT];
    draw_sprite((int16_t)(*remap_flag() + KEYBOARD_SPRITE_FIRST), button[RECT_X_MIN_WORD], button[RECT_Y_MIN_WORD], screen,
                menu_sprites);
}

#ifndef FMP_PINNED
/* THE RELEASE'S QUIT BUTTON, in the menu picture's top right corner: the word in a frame of the row's greys. A click on
 * it, or Esc, Undo or K, goes back to TOS (src/desktop.c). */
static const int16_t quit_button[2][RECT_ENTRY_WORDS] = {{0, QUIT_BUTTON_X, QUIT_BUTTON_RIGHT, QUIT_BUTTON_Y, QUIT_BUTTON_BOTTOM},
                                                         {RECT_NONE, 0, 0, 0, 0}};

static void draw_quit_button(void)
{
    static const uint8_t frame[] = {QUIT_EDGE_COLOUR, QUIT_RIM_COLOUR, QUIT_FACE_COLOUR};   /* from the outside in */
    for (int16_t inset = 0; inset < (int16_t)sizeof frame; inset++)
        fill_rect(QUIT_BUTTON_X + inset, QUIT_BUTTON_Y + inset, QUIT_BUTTON_RIGHT - inset, QUIT_BUTTON_BOTTOM - inset, frame[inset]);
    uint16_t no_args[GPRINTF_LONG_ARG / 2];      /* the text reads none: an address to hand gprintf */
    gprintf(QUIT_BUTTON_X + QUIT_TEXT_DX, QUIT_BUTTON_Y + QUIT_TEXT_DY, screen_back, QUIT_TEXT, no_args);
}
#endif

/* $11828: the main menu -- ecran1.pak behind the buttons' sprites (sprite n at main_menu_buttons[n]'s top left), the
 * keyboard layout's sprite on the sixth rectangle, then the screens swapped */
void draw_main_menu(void)
{
    show_pak_screen("ecran1.pak");
    for (int16_t index = 0; index < MAIN_MENU_BUTTON_SPRITES; index++)
        draw_sprite(index, main_menu_buttons[index][RECT_X_MIN_WORD], main_menu_buttons[index][RECT_Y_MIN_WORD], screen_back,
                    menu_sprites);
    draw_layout_button(screen_back);
#ifndef FMP_PINNED
    draw_quit_button();
#endif
    swap_screens();
}

/* $11902: credits.pak shown until a press (wait_for_press) */
void show_credits(void)
{
    show_pak_screen("credits.pak");
    swap_screens();
    wait_for_press();
}

/* $11C34: the layout flag set, then cleared when XBIOS Keytbl's unshifted table maps the A key's scancode position
 * ($10) to 'a' -- an AZERTY keyboard, the layout the game's keys are laid out for */
void detect_keyboard_layout(void)
{
    *remap_flag() = 1;
    /* Keytbl's answer, an address: from low memory's base (zero_base: GCC refuses a dereference through a constant 0) */
    uint32_t vector = (uint32_t)tos_keytbl(KEYTBL_KEEP, KEYTBL_KEEP, KEYTBL_KEEP);
    const uint8_t *const *keytab = (const uint8_t *const *)(LOW_MEMORY + vector);
    if (keytab[0][AZERTY_PROBE_SCANCODE] == AZERTY_PROBE_CHAR)
        *remap_flag() = 0;
}

/* the menu picture (the full-screen buffer past its header) on the back screen */
static void intro_picture(void)
{
    copy_32000_bytes(pak_screen_buffer + INTRO_PICTURE_OFFSET, screen_back);
}

/* $11960: the intro. The menu picture shown, the music loaded, maree3.son played with its pitch falling, and after 2 s
 * pondeuse's title rising from below the screen behind INTRO_TITLE_CLIP_Y, its stand fixed under it; the sample waited
 * out (0 back when the kit's cap ends the wait: the case is void). Then the music started and generic's sprite scrolled
 * up the screen's lower band over and over, a 2 s pause between passes, until a button or key is down; the music
 * unloaded. The front screen is saved into the full-screen buffer first, and the mouse is left hidden. */
void play_intro_sequence(void)
{
    uint8_t *entries[INTRO_ENTRIES];
    set_mouse_hidden(1);
    xbios_vsync();
    intro_picture();
    swap_screens();
    load_music();
#ifdef FMP_PINNED
    uint8_t *sample = load_file("maree3.son", 0);
#else
    /* the release's, in the start's memory when it fits (include/start_memory.h): the intro is when the program holds most */
    static const char sample_file[] = "maree3.son";
    int32_t sample_bytes = file_size(sample_file);
    start_memory_open();
    uint8_t *kept = sample_bytes > 0 ? start_memory((uint32_t)sample_bytes) : 0;
    uint8_t *sample = load_file(sample_file, kept);
#endif
    uint8_t *title_block = load_pak_resource("pondeuse", entries);
    uint8_t *title = entries[0];
    play_sample(sample, INTRO_SAMPLE_LENGTH, INTRO_SAMPLE_RATE, 1, INTRO_SAMPLE_REPEATS, 1, INTRO_SAMPLE_PITCH_STEP, 0);
    wait_2s();
    clip_y_max = INTRO_TITLE_CLIP_Y;
    for (int16_t y = INTRO_TITLE_FROM_Y; y >= INTRO_TITLE_TO_Y; y--) {
        intro_picture();
        draw_sprite_bottom(0, INTRO_TITLE_X, y, screen_back, title);
        draw_sprite_bottom(1, INTRO_TITLE_X, INTRO_TITLE_BASE_Y, screen_back, title);
        swap_screens();
    }
    if (!sample_waited_out(INTRO_SAMPLE_WAIT_PC))
        return;
    clip_y_max = INTRO_SCREEN_CLIP_Y;
    gemdos_mfree(title_block);
#ifndef FMP_PINNED
    if (!kept)
#endif
        gemdos_mfree(sample);
    start_music(music_steps);
    uint8_t *loop_block = load_pak_resource("generic", entries);
    uint8_t *sprite = entries[0];
    copy_32000_bytes(screen_front, pak_screen_buffer);
    copy_32000_bytes(pak_screen_buffer, screen_back);
    clip_y_min = INTRO_LOOP_CLIP_Y;
    for (int16_t y = INTRO_LOOP_FROM;;) {
        copy_160_byte_blocks(pak_screen_buffer + INTRO_BAND_OFFSET, screen_back + INTRO_BAND_OFFSET, INTRO_BAND_BLOCKS);
        draw_sprite(0, INTRO_LOOP_X, (int16_t)(y >> 1), screen_back, sprite);
        draw_sprite_bottom(1, INTRO_LOOP_X, INTRO_LOOP_BASE_Y, screen_back, sprite);
        swap_screens();
        if (mouse_buttons || last_key)
            break;
        if (--y <= INTRO_LOOP_TO) {
            y = INTRO_LOOP_FROM;
            wait_2s();
        }
    }
    unload_music();
    clip_y_min = 0;
    gemdos_mfree(loop_block);
}

/* $1192A: the main menu's emblem editor -- the keyboard flag parked for the child (set_trap6_vector), then Pexec(load
 * and go, "emblemes.tos", empty command line, empty environment): EMBLEMES.TOS runs as a child of FULL.PRG and its exit
 * code comes back in d0 (main_menu does not use it) */
int32_t run_emblemes(void)
{
    set_trap6_vector();
    return tos_pexec(PEXEC_LOAD_GO, ADDRESS_OF(emblemes_tos), ADDRESS_OF(pexec_empty_cmdline),
                     ADDRESS_OF(pexec_empty_env));
}

/* $11C1C: BIOS Setexc(TRAP6_VECTOR, the layout flag) -- the flag parked in an unused exception vector, where the child
 * EMBLEMES.TOS reads it back (run_emblemes calls this before its Pexec); the old vector back (Setexc's d0) */
int32_t set_trap6_vector(void)
{
    return tos_setexc(TRAP6_VECTOR, *remap_flag());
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
static void leave_menu(uint8_t *block)
{
    gemdos_mfree(block);
    start_game();
}

/* $1165A: the main menu, for ever. The keyboard layout guessed, the menu's sprites loaded (icone.PAK) and the menu
 * drawn. Each pass: a choice from last_key (menu_key_choice), else -- poll_select_input answering 2, a left click or
 * Return / Enter -- the button under the pointer; a button chosen flashes. 0 the intro then a new game (intro_chosen
 * set), 1 a new game, 2 the credits, 3 the emblem editor (run_emblemes), 4 a saved game (loading_saved_game), 5 the
 * keyboard layout toggled and its sprite redrawn on the front screen, then every button and key released. The game
 * disk is asked for before 0 and 2-4. The game never comes back (end_of_game halts; the release goes back to TOS). In the
 * release the quit button, Esc, Undo or K leave (desktop_leave), and a cancelled load redraws the menu. The choice is the
 * original's d6, which the game reads on (the take-off marker's orientation, include/regs.h): a key's `moveq`, a click's `move.w`. */
static void main_menu_loop(void);

void main_menu(void)
{
    KEEPING_REG(fmp_regs.d6, main_menu_loop());   /* the original's movem */
}

static void main_menu_loop(void)
{
    uint8_t *entries[MENU_PAK_ENTRIES];
    detect_keyboard_layout();
    uint8_t *block = load_pak_resource("icone", entries);
    menu_sprites = entries[0];
    draw_main_menu();
    set_mouse_hidden(0);
    for (;;) {
#ifndef FMP_PINNED
        if (last_key == SCANCODE_ESC || quit_key(last_key))
            desktop_leave();
#endif
        int16_t choice = menu_key_choice(last_key);
        if (choice != RECT_NONE)
            fmp_regs.d6 = (uint32_t)(int32_t)choice;
        else {
            uint16_t pressed;
            if (!select_poll(&pressed))
                return;
            if (pressed != SELECT_LEFT)
                continue;
            choice = find_rect_at(mouse_x, mouse_y, main_menu_buttons[0]);
#ifndef FMP_PINNED
            if (find_rect_at(mouse_x, mouse_y, quit_button[0]) != RECT_NONE)
                desktop_leave();
#endif
            reg_word(&fmp_regs.d6, choice);
        }
        if (choice >= 0)
            flash_menu_button(choice);
        switch (choice) {
        case MENU_INTRO_GAME:
            intro_chosen = 1;
            gemdos_mfree(block);
            prompt_game_disk();
            play_intro_sequence();
            start_game();
            break;
        case MENU_NEW_GAME:
            intro_chosen = 0;
            leave_menu(block);
            break;
        case MENU_CREDITS:
            prompt_game_disk();
            show_credits();
#ifndef FMP_PINNED
            wait_input_released();               /* the press that ends them, no choice of the menu's (Esc would quit) */
#endif
            draw_main_menu();
            break;
        case MENU_EMBLEMS:
            prompt_game_disk();
#ifdef FMP_PINNED
            run_emblemes();
#else
            emblem_editor();                     /* the release build's: the editor in-process (include/emblem.h) */
#endif
            draw_main_menu();
            break;
        case MENU_LOAD_GAME:
            prompt_game_disk();
#ifndef FMP_PINNED
            if (!choose_saved_game()) {          /* cancelled: back to the menu (disk.c), its picture on the game disk */
                prompt_game_disk();
                wait_input_released();           /* the prompt's press, no choice of the menu's */
                draw_main_menu();
                break;
            }
#endif
            loading_saved_game = 1;
            intro_chosen = 0;
            leave_menu(block);
            break;
        case MENU_LAYOUT:
            *remap_flag() ^= 1;
            set_mouse_hidden(1);
            xbios_vsync();
            draw_layout_button(screen_front);
            set_mouse_hidden(0);
            if (!input_released_polled())
                return;
            break;
        }
    }
}
