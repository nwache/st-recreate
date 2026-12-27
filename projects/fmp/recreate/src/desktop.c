/* The release build's start and exit under TOS (include/desktop.h). Release only: the original has neither.
 *
 * THE START (desktop_enter), before the game touches the machine, so a refusal only has to print and end: the pointer
 * of the desktop hidden, disk errors answered to the program instead of the desktop's alert, a colour screen and enough
 * memory wanted, the game's files found -- in the current folder or its parent (FMP\AUTO\FULL.PRG opened from the
 * desktop runs in FMP\AUTO, its files in FMP) -- and, on a hard disk, each of them looked for. Then what the game changes
 * is kept, and the screen put in low resolution.
 *
 * THE EXIT (desktop_leave): each of those put back, in the reverse order. */
#include "desktop.h"

#ifndef FMP_PINNED
#include "machine.h"
#include "cursor.h"
#include "gfx.h"
#include "ikbd.h"
#include "misc.h"
#include "players.h"
#include "playfield.h"
#include "screen.h"
#include "sound.h"
#include "ste.h"
#include "text.h"
#include "tos.h"

/* ---- the TOS calls of this file alone ---- */
#define GEMDOS_CRAWCIN      0x07                 /* a key, not echoed, Ctrl-C an ordinary one */
#define GEMDOS_CCONIS       0x0b                 /* nonzero: a key waits */
#define GEMDOS_DSETPATH     0x3b
#define GEMDOS_DGETPATH     0x47
#define CURRENT_DRIVE       0
#define FOLDER_BYTES        128                  /* GEMDOS's longest path */
#define XBIOS_KBRATE        35
#define KBRATE_ASK          0xffffu              /* Kbrate(-1, -1): the delay before a held key repeats, 1/50 s, in the high byte */
#define KEEP_ADDRESS        0xffffffffu          /* Setscreen: this one left as it is */
#define REZ_LOW             0
#define REZ_MEDIUM          1                    /* above it: a monochrome monitor (2), or no ST resolution */
#define ETV_CRITIC_VECTOR   0x101                /* Setexc's number for etv_critic */
#define PALETTE             ((volatile uint16_t *)0xffff8240u)
#define PALETTE_COLOURS     16
#define CONSOLE_CLEAR       "\033E"
#define CONSOLE_HEADING     CONSOLE_CLEAR "FULL METAL PLANETE\r\n\r\n"

extern char fmp_critical_error[];                /* atari/release/entry.S: etv_critic's handler, the error handed back */

/* the free memory the game wants in one block once loaded, from its Mallocs (STATUS.md "Hard disk, steps 2 to 4"): the
 * intro holds 314,953 bytes with its music, a new game about 318,000 with the set-up screen's emblem dialog open */
#define MEMORY_WANTED_KB    320
#define TEXT_OF(number)     #number
#define NUMBER_TEXT(name)   TEXT_OF(name)        /* a named number, in a message */

/* what the exit puts back */
static struct {
    uint32_t physbase, logbase, critic, timer_a;
    uint16_t palette[PALETTE_COLOURS];
    int16_t rez;
    uint8_t conterm;
    char folder[FOLDER_BYTES];                   /* the one it was started in, when the game's files are in its parent */
} kept;

volatile uint8_t quit_requested;

/* ---- the AES, there when the desktop started the program and not from the AUTO folder ---- */
#define AES_TRAP_CODE       200                  /* trap #2's d0 for the AES */
#define APPL_INIT           10
#define APPL_EXIT           19
#define GRAF_MOUSE          78
#define MOUSE_OFF           256
#define MOUSE_ON            257
#define AES_GLOBALS         15
#define AES_VERSION         0                    /* global[0], which appl_init fills: 0 still means no AES */

static uint16_t aes_global[AES_GLOBALS];

static void aes_call(uint16_t opcode, uint16_t ints_in, uint16_t addresses_in, uint16_t argument)
{
    uint16_t control[5] = {opcode, ints_in, 1, addresses_in, 0};
    uint16_t int_in[1] = {argument}, int_out[8];
    uint32_t addr_in[1] = {0}, addr_out[1];
    const void *const block[6] = {control, aes_global, int_in, int_out, addr_in, addr_out};
    register uint32_t code __asm__("d0") = AES_TRAP_CODE;
    register const void *at __asm__("d1") = block;
    __asm__ volatile("trap #2" : "+d"(code), "+d"(at) :: "d2", "a0", "a1", "a2", "cc", "memory");
}

static void hide_desktop_pointer(void)
{
    aes_call(APPL_INIT, 0, 0, 0);
    if (aes_global[AES_VERSION])
        aes_call(GRAF_MOUSE, 1, 1, MOUSE_OFF);
}

static void show_desktop_pointer(void)
{
    if (!aes_global[AES_VERSION])
        return;
    aes_call(GRAF_MOUSE, 1, 1, MOUSE_ON);
    aes_call(APPL_EXIT, 0, 0, 0);
}

/* ---- the console, before the game has the screen ---- */
static void print(const char *text)
{
    tos_cconws(ADDRESS_OF(text));
}

/* a key; its scancode */
static uint8_t console_key(void)
{
    return (uint8_t)((uint32_t)TOS_CALL(fmp_gemdos, GEMDOS_CRAWCIN) >> 16);
}

static int16_t set_path(const char *path)
{
    return (int16_t)TOS_CALL(fmp_gemdos, GEMDOS_DSETPATH, TOS_LONG(ADDRESS_OF(path)));
}

/* the folder the program was started in: not every GEMDOS gives a parent its own back */
static void restore_folder(void)
{
    if (kept.folder[0])
        set_path(kept.folder);
    kept.folder[0] = 0;
}

/* until no key is held, the waiting ones dropped: the key that started the program, still down, would be let go under
 * the game's driver, and TOS, which never saw that, would repeat it for ever after the exit. A held key shows by its
 * repeat: none in the time TOS takes to start one */
static void wait_keys_up(void)
{
    uint16_t delay = (uint16_t)TOS_CALL(fmp_xbios, XBIOS_KBRATE, KBRATE_ASK, KBRATE_ASK) >> 8;
    uint16_t frames = (uint16_t)(2 * delay + 2); /* VBLs: enough of them at 71 Hz too */
    do {
        while (TOS_CALL(fmp_gemdos, GEMDOS_CCONIS))
            console_key();
        for (uint16_t n = 0; n < frames; n++)
            xbios_vsync();
    } while (TOS_CALL(fmp_gemdos, GEMDOS_CCONIS));
}

/* back to TOS: the desktop's alert for disk errors and its pointer, then the end */
static void __attribute__((noreturn)) end_program(void)
{
    restore_folder();
    bios_setexc(ETV_CRITIC_VECTOR, kept.critic);
    show_desktop_pointer();
    for (;;)
        tos_pterm0();                            /* never comes back */
}

/* the game cannot run: why (`name`, when given, opens the text), a key, and back to TOS */
static void __attribute__((noreturn)) refuse(const char *name, const char *why)
{
    print(CONSOLE_HEADING);
    if (name)
        print(name);
    print(why);
    print("\r\n\r\nPress a key.\r\n");
    wait_keys_up();
    console_key();
    print(CONSOLE_CLEAR);
    end_program();
}

/* ---- the game's files ---- */
/* every file the game loads (the test: atari/release/test_release.py), the deployments' fourteen apart */
static const char *const game_files[] = {
    "TOUTSPR.PAK", "MAREE.PAK", "CADRE.PAK", "ICONE.PAK", "ECRAN1.PAK", "CREDITS.PAK", "SELECT3.PAK", "BEST.PAK",
    "PONDEUSE.PAK", "GENERIC.PAK", "MUSIQUE.PAK", "SONFUL.PAK", "FMPALET.PAK", "DIR.SPR", "EMBLEMES.SPR", "ASTROFIN.SPR",
    "MAREE3.SON",
};
#define DEPLOY_FILES        14                   /* DEPLOI01.DEP up */
#define DEPLOY_TENS_AT      6                    /* the two digits' place in the name */

static int file_there(const char *name)
{
    int16_t handle = (int16_t)gemdos_fopen(name, 0);
    if (handle < 0)
        return 0;
    gemdos_fclose(handle);
    return 1;
}

/* the current folder made the one the game's files are in, itself or its parent; 0, and the folder as it was, when
 * neither holds them */
static int find_game_folder(void)
{
    if (game_disk_present())
        return 1;
    if ((int16_t)TOS_CALL(fmp_gemdos, GEMDOS_DGETPATH, TOS_LONG(ADDRESS_OF(kept.folder)), CURRENT_DRIVE) < 0)
        kept.folder[0] = 0;
    if (!kept.folder[0])                         /* the root, which has no parent */
        return 0;
    if (set_path("..") >= 0 && game_disk_present())
        return 1;
    restore_folder();
    return 0;
}

/* on a hard disk, where no other disk can bring it: the first missing file named, and back to TOS */
static void want_every_file(void)
{
    static const char missing[] = " is missing.\r\n\r\nPut the game's files in the folder\r\nof FULL.PRG, or in the one above it.";
    for (unsigned n = 0; n < sizeof game_files / sizeof game_files[0]; n++)
        if (!file_there(game_files[n]))
            refuse(game_files[n], missing);
    static char deployment[] = "DEPLOI00.DEP";
    for (int n = 1; n <= DEPLOY_FILES; n++) {
        deployment[DEPLOY_TENS_AT] = (char)('0' + n / 10);
        deployment[DEPLOY_TENS_AT + 1] = (char)('0' + n % 10);
        if (!file_there(deployment))
            refuse(deployment, missing);
    }
}

/* the game's files found, on a floppy its disk asked for until it is in */
static void find_game_files(void)
{
    int found = find_game_folder();
    if (on_hard_disk()) {
        want_every_file();                       /* none found: names the first */
        return;
    }
    while (!found) {
        print(CONSOLE_HEADING "Insert the game's disk and press a key.\r\nEsc: quit.\r\n");
        wait_keys_up();
        if (console_key() == SCANCODE_ESC) {
            print(CONSOLE_CLEAR);
            end_program();
        }
        found = find_game_folder();
    }
}

/* ---- the machine ---- */
static int32_t keep_machine_sv(void)
{
    kept.timer_a = be32(LOW_MEMORY + TIMER_A_VECTOR);
    kept.conterm = LOW_MEMORY[CONTERM];
    const volatile uint16_t *colour = PALETTE;
    __asm__("" : "+a"(colour));                  /* apart from kept: GCC would index both from one address outside the
                                                  * program, which no GEMDOS fixup may hold */
    for (int n = 0; n < PALETTE_COLOURS; n++)
        kept.palette[n] = *colour++;
    return 0;
}

/* a sound cut (its end's own restore of the MFP), the PSG and the STE's DMA silent, the STE's video as TOS has it */
static int32_t restore_machine_sv(void)
{
    mask_interrupts();                           /* until Supexec's own return */
    if (sample_playing) {
        restore_mfp_state();
        sample_playing = 0;
    }
    ym_silence_all();
#ifdef FMP_STE
    ste_sound_stop_sv();
    playfield_reset_sv();
#endif
    wr32(LOW_MEMORY + TIMER_A_VECTOR, kept.timer_a);
    LOW_MEMORY[CONTERM] = kept.conterm;
    return 0;
}

void desktop_enter(void)
{
    hide_desktop_pointer();
    kept.critic = (uint32_t)bios_setexc(ETV_CRITIC_VECTOR, ADDRESS_OF(fmp_critical_error));
    kept.rez = (int16_t)xbios_getrez();
    if (kept.rez > REZ_MEDIUM)
        refuse(0, "The game needs a colour monitor,\r\nin low or medium resolution.");
    if (gemdos_malloc_largest() < MEMORY_WANTED_KB * 1024L)
        refuse(0, "Not enough memory: the game needs\r\n" NUMBER_TEXT(MEMORY_WANTED_KB) " KB free beside the program.");
    find_game_files();
    wait_keys_up();
    kept.physbase = (uint32_t)xbios_physbase();
    kept.logbase = (uint32_t)xbios_logbase();
    tos_supexec(ADDRESS_OF(keep_machine_sv));
    if (kept.rez != REZ_LOW)
        tos_setscreen(KEEP_ADDRESS, KEEP_ADDRESS, REZ_LOW);
}

void desktop_leave(void)
{
    wait_input_released();                       /* the key that asked: its release is the game's driver's to take */
    set_mouse_hidden(1);
    remove_mouse_cursor();                       /* its VBL routine drives the STE's sound and video too: first */
    tos_supexec(ADDRESS_OF(restore_machine_sv));
    remove_timer_c();
    ikbd_remove();
    remove_swap_trap();
    tos_setscreen(kept.logbase, kept.physbase, kept.rez);
    print(CONSOLE_CLEAR);
    xbios_setpalette(kept.palette);
    xbios_vsync();                               /* the palette is the VBL's to set, from this program's memory */
    end_program();
}

/* ---- quitting a game ---- */
#define QUIT_PROMPT         "QUIT THE GAME ? (Y/N)"

int quit_key(uint8_t key)
{
    return key == SCANCODE_UNDO || key == SCANCODE_K;
}

/* the key that types a Y on this keyboard (a German one has it on another key): its scancode as the keyboard sent it --
 * scancode_remap_table swaps keys in pairs, so it undoes itself -- in XBIOS Keytbl's unshifted table */
static int yes_key(uint8_t key)
{
    if (keyboard_remap)
        key = scancode_remap_table[key];
    const uint8_t *const *tables = (const uint8_t *const *)(uintptr_t)tos_keytbl(KEEP_ADDRESS, KEEP_ADDRESS, KEEP_ADDRESS);
    return tables[0][key] == 'y';
}

/* the turn's clock stands still meanwhile. The question is drawn on the other screen: a no shows this one again, and the
 * pointer as it was (the landing has it hidden) */
void ask_quit(void)
{
    uint8_t pointer = cursor_visible;
    int16_t running = timer_running;
    timer_running = 0;
    set_mouse_hidden(1);
    xbios_vsync();
    show_banner(QUIT_PROMPT);
    wait_input_released();
    uint8_t key;
    while (!(key = last_key) && !mouse_buttons)
        ;
    if (key && yes_key(key))
        desktop_leave();
    wait_input_released();
    swap_screens();
    timer_running = running;
    if (pointer)
        set_mouse_hidden(0);
}
#endif
