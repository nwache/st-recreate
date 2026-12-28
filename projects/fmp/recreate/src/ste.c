/* The STE's extras for the release build: detection, the keys and their flash (include/ste.h). Compiled only into the
 * release program (atari/release/release.py), and only with FMP_STE; the 68000's alone. */
#include "ste.h"

#ifdef FMP_STE
#include "machine.h"
#include "desktop.h"
#include "tos.h"
#include "ikbd.h"

/* what the system holds (supervisor reads) */
#define COOKIE_JAR          0x5a0u               /* _p_cookies: the jar's address, 0 before TOS 1.06 */
#define SYSBASE             0x4f2u               /* _sysbase: the OS header, its version word 2 on */
#define OS_VERSION_AT       2
#define PHYSTOP             0x42eu               /* phystop: the end of RAM */
#define COOKIE_ALIGN        1u                   /* a jar's address is even */
#define COOKIE_SND          0x5f534e44u          /* "_SND": the sound hardware, a bit each */
#define SND_DMA8            0x2u                 /* ...bit 1: the STE's 8-bit DMA sound */
#define COOKIE_MCH          0x5f4d4348u          /* "_MCH": the machine, its family in the high word */
#define MCH_STE             1u                   /* ...the STE and Mega STE (their video's fine scroll) */
#define MCH_FAMILY_SHIFT    16
#define TOS_HAS_BLITMODE    0x0102u              /* XBIOS Blitmode arrived with TOS 1.02 */
#define XBIOS_BLITMODE      64
#define BLITMODE_ASK        0xffffu              /* Blitmode(-1): the state, changing nothing */
#define BLITMODE_PRESENT    0x2u                 /* ...bit 1: a blitter is fitted */
/* what read_system_sv answers */
#define SYSTEM_DMA_SOUND    0x1u
#define SYSTEM_BLITMODE     0x2u
#define SYSTEM_STE_VIDEO    0x4u

/* the flash: colour 0 (the border, and the picture's colour-0 pixels) for a few frames */
#define PALETTE_0           ((volatile uint16_t *)0xffff8240u)
#define FLASH_ON            0x070                /* green: the key turned a feature on */
#define FLASH_OFF           0x700                /* red: ...off */
#define FLASH_FRAMES        50                   /* VBLs: a second at 50 Hz (seen through Hatari's frame skipping too) */
#define PALETTE_BITS        0x0fff               /* what the register holds (an ST reads 0x777 of them back) */

uint8_t ste_present;
volatile uint8_t ste_enabled;
volatile uint8_t ste_typing;
static volatile uint8_t flash_frames;
static volatile uint16_t flash_saved, flash_shown;
static volatile uint8_t swallowed;               /* the keys whose press ste_key took: their release is taken too */
#define IPL_KEYBOARD        0x2600               /* SR: supervisor, the ACIA's level (6) masked */

/* the SR raised to mask the keyboard interrupt, the old one back */
static uint16_t mask_keyboard(void)
{
    uint16_t sr;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w %1,%%sr" : "=d"(sr) : "i"(IPL_KEYBOARD) : "cc", "memory");
    return sr;
}

static void unmask(uint16_t sr)
{
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "cc", "memory");
}

/* (supervisor) the cookie jar's _SND, and whether the TOS has Blitmode */
static int32_t read_system_sv(void)
{
    int32_t found = 0;
    uint32_t jar = be32(LOW_MEMORY + COOKIE_JAR);   /* LOW_MEMORY: tos.h's, as the VBL queue's */
    if (!jar || (jar & COOKIE_ALIGN) || jar >= be32(LOW_MEMORY + PHYSTOP))
        jar = 0;                                 /* no jar (before TOS 1.06), or not one a TOS set */
    for (const uint32_t *cookie = (const uint32_t *)(uintptr_t)jar; cookie && cookie[0]; cookie += 2)
        if (cookie[0] == COOKIE_SND && (cookie[1] & SND_DMA8))
            found |= SYSTEM_DMA_SOUND;
        else if (cookie[0] == COOKIE_MCH && cookie[1] >> MCH_FAMILY_SHIFT == MCH_STE)
            found |= SYSTEM_STE_VIDEO;
    const uint8_t *os = (const uint8_t *)(uintptr_t)be32(LOW_MEMORY + SYSBASE);
    if (be16(os + OS_VERSION_AT) >= TOS_HAS_BLITMODE)
        found |= SYSTEM_BLITMODE;
    return found;
}

/* the extras' buffers are Malloc'd, not in the BSS, so that a machine without the hardware does not pay for them; and
 * only while the block they come from still leaves what desktop_enter checked for. GEMDOS frees them with the program */
uint8_t *ste_buffer(uint32_t bytes)
{
    return malloc_leaving(MEMORY_WANTED_KB * 1024uL, gemdos_malloc_largest(), bytes);
}

/* at start-up: every feature the machine has (the DMA sound only with its ring), each turned on. The mixer is set
 * wherever there is DMA hardware: the PSG goes through it too */
void ste_detect(void)
{
    int32_t system = tos_supexec((uint32_t)(uintptr_t)read_system_sv);
    uint8_t present = 0;
    if (system & SYSTEM_DMA_SOUND) {
        tos_supexec((uint32_t)(uintptr_t)ste_sound_init_sv);
        if (ste_sound_alloc())
            present |= STE_DMA_SOUND;
    }
    if ((system & SYSTEM_BLITMODE) && (TOS_CALL(fmp_xbios, XBIOS_BLITMODE, BLITMODE_ASK) & BLITMODE_PRESENT)) {
        present |= STE_BLITTER;
        ste_blit_alloc();
    }
    if (system & SYSTEM_STE_VIDEO)
        present |= STE_VIDEO;
    ste_present = present;
    ste_enabled = present & STE_ALL;
#ifdef FMP_STE_SELFTEST
    ste_selftest();                              /* the test build's: atari/release/blit_check.py */
#endif
}

/* (the keyboard interrupt) colour 0 green or red until ste_vbl puts it back; the colour to put back is the one before
 * the flash, or the program's own when it set a palette during one */
static void flash(int on)
{
    if (!flash_frames || (*PALETTE_0 & PALETTE_BITS) != (flash_shown & PALETTE_BITS))
        flash_saved = *PALETTE_0;
    *PALETTE_0 = on ? FLASH_ON : FLASH_OFF;
    flash_shown = *PALETTE_0;                    /* as the register reads it back */
    flash_frames = FLASH_FRAMES;
}

/* (VBL) the flash's end: colour 0 as it was, unless the program set a palette meanwhile (the register no longer
 * holds the flash) */
void ste_vbl(void)
{
    if (ste_present & STE_DMA_SOUND)
        ste_sound_vbl();
    if (!flash_frames)
        return;
    uint16_t sr = mask_keyboard();               /* a key's flash cannot fall between the count and the restore */
    if (!--flash_frames && (*PALETTE_0 & PALETTE_BITS) == (flash_shown & PALETTE_BITS))
        *PALETTE_0 = flash_saved;
    unmask(sr);
}

/* the features a key stands for, 0 for any other key */
static uint8_t key_features(uint8_t key)
{
    switch (key) {
    case STE_KEY_BLITTER:   return STE_BLITTER;
    case STE_KEY_DMA_SOUND: return STE_DMA_SOUND;
    case STE_KEY_BOTH:      return STE_ALL;
    default:                return 0;
    }
}

/* (the keyboard interrupt) a raw scancode: V flips the blitter, C the DMA sound; X turns both off when both are on,
 * else both on (only what the machine has, each time). 1 when the key was taken -- its press toggled, and later its
 * release -- so it never reaches last_key. A key for no feature present, a press while a text field types, and the
 * release of a press the game had, are the game's. */
int ste_key(uint8_t code)
{
    _Static_assert(STE_KEY_DMA_SOUND == STE_KEY_BOTH + 1 && STE_KEY_BLITTER == STE_KEY_BOTH + 2, "X, C, V: consecutive");
    uint8_t key = code & SCANCODE_MASK, features = (uint8_t)(key_features(key) & ste_present);
    if (!features)
        return 0;
    uint8_t bit = (uint8_t)(1u << (key - STE_KEY_BOTH));   /* X, C, V: bits 0, 1, 2 of swallowed */
    if (code & SCANCODE_RELEASE) {               /* the release of a press taken here is taken; any other the game's */
        if (!(swallowed & bit))
            return 0;
        swallowed &= (uint8_t)~bit;
        return 1;
    }
    if (ste_typing)
        return 0;
    swallowed |= bit;
    uint8_t enabled = ste_enabled;
    if (key == STE_KEY_BOTH)
        enabled = (enabled & features) == features ? (uint8_t)(enabled & ~features) : (uint8_t)(enabled | features);
    else
        enabled ^= features;
    ste_enabled = enabled;
    flash((enabled & features) != 0);
    return 1;
}
#endif
