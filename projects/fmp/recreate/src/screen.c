/* The screen module, verified against the original on the target (make test; gen_batch6.py, gen_batch14.py,
 * gen_batch38.py, gen_batch85.py). Native (batch 131): random16's seed, the two screen pointers, the back screen's block,
 * the kept trap #5 vector and the swap's wait words are defined here, pinned (include/fmp_at.h). */
#include "machine.h"
#include "fmp_at.h"
#include "screen.h"
#include "crt0.h"
#include "gfx.h"
#include "pak.h"
#include "tos.h"
#include "hw.h"
#include "sched.h"
#include "sr.h"

FMP_AT(0x2a15a) uint16_t random_seed[RANDOM_WORDS] = {0x349a, 0xacdc};
FMP_AT(0x2ab48) uint8_t *screen_front;
FMP_AT(0x2ab70) uint8_t *screen_back;
FMP_AT(0x2bb4c) uint8_t *screen_back_alloc;
FMP_AT(0x2a260) uint32_t saved_trap5_vector;
FMP_AT(0x2a25c) uint16_t swap_wait_flag;
FMP_AT(0x2a25e) uint16_t swap_wait_polls;

/* $26548 (asm): a 32-bit shift register (random_seed: high, low) shifted left 16 times, each time taking in
 * bit 13 ^ bit 14 of the low half (the original's `lsl #1; eor; lsl #2` leaves it in X, and two `roxl`s shift
 * it in); returns the high half, zero-extended */
uint32_t random16(void)
{
    for (int shift = 0; shift < RANDOM_SHIFTS; shift++) {
        uint16_t low = random_seed[RANDOM_LOW], high = random_seed[RANDOM_HIGH];
        uint16_t fed = (uint16_t)((((low << 1) ^ low) >> RANDOM_TAP_BIT) & 1);
        random_seed[RANDOM_HIGH] = (uint16_t)((high << 1) | fed);
        random_seed[RANDOM_LOW] = (uint16_t)((low << 1) | (high >> 15));
    }
    return random_seed[RANDOM_HIGH];
}

/* $2657E: name + ".PAK" loaded: the packed and unpacked sizes, a block of unpacked + PAK_SLACK bytes, the
 * packed bytes read into its top (word-aligned) and decompressed in place towards its bottom, the back screen
 * lending its memory for the tables; then a pointer to each container entry into entries. Returns the block,
 * 0 when the file does not open. The file's sizes and the container's offsets are the 68000's big-endian longs, read natively (target only). */
uint8_t *load_pak_resource(const char *name, uint8_t **entries)
{
    char path[PAK_NAME_BYTES];
    uint32_t packed_size, unpacked_size;
    crt_strcpy(LEGACY_IMAGE, LEGACY_ADDRESS(path), LEGACY_ADDRESS(name));
    crt_strcat(LEGACY_IMAGE, LEGACY_ADDRESS(path), LEGACY_ADDRESS(".PAK"));
    int16_t handle = (int16_t)gemdos_fopen_alt(LEGACY_IMAGE, LEGACY_ADDRESS(path), 0);
    if (handle < 0)
        return 0;
    gemdos_fread_alt(LEGACY_IMAGE, handle, sizeof packed_size, LEGACY_ADDRESS(&packed_size));
    gemdos_fread_alt(LEGACY_IMAGE, handle, sizeof unpacked_size, LEGACY_ADDRESS(&unpacked_size));
    uint8_t *block = (uint8_t *)(uintptr_t)gemdos_malloc(LEGACY_IMAGE, unpacked_size + PAK_SLACK);
    uint8_t *packed = (uint8_t *)(((uintptr_t)block + unpacked_size + PAK_SLACK - packed_size + 1) & ~(uintptr_t)1);
    gemdos_fread_alt(LEGACY_IMAGE, handle, packed_size, LEGACY_ADDRESS(packed));
    gemdos_fclose_alt(LEGACY_IMAGE, handle);
    decompress_pak_data(packed, block, screen_back);
    int16_t count = (int16_t)be16(block);
    for (int16_t entry = 0; entry < count; entry++)
        entries[entry] = block + be32(block + PAK_COUNT_BYTES + (int32_t)entry * PAK_ENTRY_BYTES);
    return block;
}

/* $26A7E: swap_screens' trap #5 handler (supervisor): with every interrupt masked, the front and back screen pointers
 * swapped, the new back screen put in V_BAS_AD and the new front's high and mid bytes in the Shifter's video base; then
 * at IPL 3, its polls of FRCLOCK counted until the VBL moves it. Off target the wait goes through the kit's
 * scheduled-write model and the register store through its hardware-write ledger. */
void swap_screens_trap5(void)
{
    sr_write(SR_IPL7);
    uint8_t *back = screen_front, *front = screen_back;
    screen_front = front;
    screen_back = back;
    wr32(TOS_SYSVARS + V_BAS_AD, LEGACY_ADDRESS(back));
    /* the original reads the long back first and keeps bytes 0 and 2, which no Shifter register holds: the model
     * serves those reads as 0, and the hardware ignores the bytes written there */
    uint32_t base = LEGACY_ADDRESS(front);
    hw_write32(VIDEO_BASE_REG, (base & VIDEO_BASE_HIGH) | ((base >> 8) & VIDEO_BASE_MID));
    sr_write(SR_IPL3);
    swap_wait_flag = 0;
    swap_wait_polls = 0;
    uint32_t start = be32(TOS_SYSVARS + FRCLOCK), now;
    do {
        swap_wait_polls++;
        if (!sched_poll32(TOS_SYSVARS, FRCLOCK, SWAP_VBL_WAIT_PC, &now))
            return;
    } while (now == start);
}

/* $26A4A: `trap #5` into the handler above. On target the C traps into it (the program runs in user mode, the
 * Shifter needs the supervisor); on the host it is called. */
void swap_screens(void)
{
#ifdef FMP_TARGET
    __asm__ volatile("trap #5" ::: "d0", "cc", "memory");
#else
    swap_screens_trap5();
#endif
}

/* $26A4E: swap_screens' trap #5 handler (swap_screens_trap5) installed by BIOS Setexc, the vector it replaced kept */
void install_swap_trap(void)
{
    saved_trap5_vector = (uint32_t)tos_setexc(LEGACY_IMAGE, SWAP_TRAP_VECTOR, SWAP_TRAP_HANDLER);
}

/* $26A68: the kept trap #5 vector put back */
void remove_swap_trap(void)
{
    tos_setexc(LEGACY_IMAGE, SWAP_TRAP_VECTOR, saved_trap5_vector);
}

/* $264C6: the front screen where XBIOS Physbase says, the back one in a Malloc block (kept for free_screens) from
 * its next 256-byte boundary (the block's address shifted right signed, as the original's asr.l), the clip box the
 * whole screen, the swap trap installed, then nop_stub */
void init_screens(void)
{
    screen_front = (uint8_t *)(uintptr_t)xbios_physbase(LEGACY_IMAGE);
    screen_back_alloc = (uint8_t *)(uintptr_t)gemdos_malloc(LEGACY_IMAGE, SCREEN_BACK_BYTES);
    int32_t page = (int32_t)LEGACY_ADDRESS(screen_back_alloc) >> SCREEN_ALIGN_SHIFT;
    screen_back = (uint8_t *)(uintptr_t)((uint32_t)(page + 1) << SCREEN_ALIGN_SHIFT);
    clip_x_min = 0;
    clip_x_max = CLIP_RIGHT_EDGE;
    clip_y_min = 0;
    clip_y_max = CLIP_BOTTOM_EDGE;
    install_swap_trap();
    nop_stub(LEGACY_IMAGE);
}

/* $2652C: the back screen's block freed, the trap #5 vector put back */
void free_screens(void)
{
    gemdos_mfree(LEGACY_IMAGE, LEGACY_ADDRESS(screen_back_alloc));
    remove_swap_trap();
}
