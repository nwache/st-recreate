/* screen module helpers, verified against the original by test/test_catalog.py (gen_batch6.py). */
#include "machine.h"
#include "screen.h"
#include "crt0.h"
#include "frame.h"
#include "gfx.h"
#include "pak.h"
#include "tos.h"
#include "cursor.h"
#include "hw.h"
#include "sched.h"
#include "sr.h"

/* $26548 (asm): a 32-bit shift register (RANDOM_HIGH:RANDOM_LOW) shifted left 16 times, each time taking in
 * bit 13 ^ bit 14 of the low half (the original's `lsl #1; eor; lsl #2` leaves it in X, and two `roxl`s shift
 * it in); returns the high half, zero-extended */
uint32_t random16(uint8_t *image)
{
    for (int shift = 0; shift < RANDOM_SHIFTS; shift++) {
        uint16_t low = be16(image + RANDOM_LOW), high = be16(image + RANDOM_HIGH);
        uint16_t fed = (uint16_t)((((low << 1) ^ low) >> RANDOM_TAP_BIT) & 1);
        wr16(image + RANDOM_HIGH, (uint16_t)((high << 1) | fed));
        wr16(image + RANDOM_LOW, (uint16_t)((low << 1) | (high >> 15)));
    }
    return be16(image + RANDOM_HIGH);
}

/* $2657E: name + ".PAK" loaded: the packed and unpacked sizes, a block of unpacked + PAK_SLACK bytes, the
 * packed bytes read into its top (word-aligned) and decompressed in place towards its bottom, the back screen
 * lending its memory for the tables; then a pointer to each container entry into entries_out. Returns the
 * block, 0 when the file does not open. */
uint32_t load_pak_resource(uint8_t *image, uint32_t name, uint32_t entries_out)
{
    FRAME_ARRAY(path, PAK_NAME_BYTES);
    FRAME_ARRAY(packed_size, PAK_FILE_LONG);
    FRAME_ARRAY(unpacked_size, PAK_FILE_LONG);
    uint32_t block = 0;
    crt_strcpy(image, path, name);
    crt_strcat(image, path, PAK_SUFFIX);
    int16_t handle = (int16_t)gemdos_fopen_alt(image, path, 0);
    if (handle < 0)
        return block;
    gemdos_fread_alt(image, handle, PAK_FILE_LONG, packed_size);
    gemdos_fread_alt(image, handle, PAK_FILE_LONG, unpacked_size);
    block = (uint32_t)gemdos_malloc(image, be32(image + unpacked_size) + PAK_SLACK);
    uint32_t packed = (block + be32(image + unpacked_size) + PAK_SLACK - be32(image + packed_size) + 1) & ~1u;
    gemdos_fread_alt(image, handle, be32(image + packed_size), packed);
    gemdos_fclose_alt(image, handle);
    decompress_pak_data(image + packed, image + block, image + be32(image + SCREEN_BACK_PTR));
    int16_t count = (int16_t)be16(image + block);
    for (int16_t entry = 0; entry < count; entry++) {
        uint32_t offset = (uint32_t)((int32_t)entry * 4);
        wr32(image + (entries_out + offset), be32(image + (block + offset + PAK_COUNT_BYTES)) + block);
    }
    return block;
}

/* $26A7E: swap_screens' trap #5 handler (supervisor): with every interrupt masked, the front and back screen pointers
 * swapped, the new back screen put in V_BAS_AD and the new front's high and mid bytes in the Shifter's video base; then
 * at IPL 3, its polls of FRCLOCK counted until the VBL moves it. Off target the wait goes through the kit's
 * scheduled-write model and the register store through its hardware-write ledger. */
void swap_screens_trap5(uint8_t *image)
{
    sr_write(SR_IPL7);
    uint32_t back = be32(image + SCREEN_FRONT_PTR), front = be32(image + SCREEN_BACK_PTR);
    wr32(image + SCREEN_FRONT_PTR, front);
    wr32(image + SCREEN_BACK_PTR, back);
    wr32(image + V_BAS_AD, back);
    /* the original reads the long back first and keeps bytes 0 and 2, which no Shifter register holds: the model
     * serves those reads as 0, and the hardware ignores the bytes written there */
    hw_write32(VIDEO_BASE_REG, (front & 0x00ff0000u) | ((front >> 8) & 0xffu));
    sr_write(SR_IPL3);
    wr16(image + SWAP_WAIT_FLAG, 0);
    wr16(image + SWAP_WAIT_POLLS, 0);
    uint32_t start = be32(image + FRCLOCK), now;
    do {
        wr16(image + SWAP_WAIT_POLLS, (uint16_t)(be16(image + SWAP_WAIT_POLLS) + 1));
        if (!sched_poll32(image, FRCLOCK, SWAP_VBL_WAIT_PC, &now))
            return;
    } while (now == start);
}

/* $26A4A: `trap #5` into the handler above. On target the C traps into it (the program runs in user mode, the
 * Shifter needs the supervisor); on the host it is called. */
void swap_screens(uint8_t *image)
{
#ifdef FMP_TARGET
    (void)image;
    __asm__ volatile("trap #5" ::: "d0", "cc", "memory");
#else
    swap_screens_trap5(image);
#endif
}

/* $26A4E: swap_screens' trap #5 handler (swap_screens_trap5) installed by BIOS Setexc, the vector it replaced kept */
void install_swap_trap(uint8_t *image)
{
    wr32(image + SAVED_TRAP5_VECTOR, (uint32_t)tos_setexc(image, SWAP_TRAP_VECTOR, SWAP_TRAP_HANDLER));
}

/* $26A68: the kept trap #5 vector put back */
void remove_swap_trap(uint8_t *image)
{
    tos_setexc(image, SWAP_TRAP_VECTOR, be32(image + SAVED_TRAP5_VECTOR));
}

/* $264C6: the front screen where XBIOS Physbase says, the back one in a Malloc block (kept for free_screens) from
 * its next 256-byte boundary (the block's address shifted right signed, as the original's asr.l), the clip box the
 * whole screen, the swap trap installed, then nop_stub */
void init_screens(uint8_t *image)
{
    wr32(image + SCREEN_FRONT_PTR, (uint32_t)xbios_physbase(image));
    uint32_t block = (uint32_t)gemdos_malloc(image, SCREEN_BACK_ALLOC);
    wr32(image + SCREEN_BACK_BLOCK, block);
    wr32(image + SCREEN_BACK_PTR, (uint32_t)((((int32_t)block >> SCREEN_ALIGN_SHIFT) + 1) << SCREEN_ALIGN_SHIFT));
    wr16(image + CLIP_X_MIN, 0);
    wr16(image + CLIP_X_MAX, CLIP_RIGHT_EDGE);
    wr16(image + CLIP_Y_MIN, 0);
    wr16(image + CLIP_Y_MAX, CLIP_BOTTOM_EDGE);
    install_swap_trap(image);
    nop_stub(image);
}

/* $2652C: the back screen's block freed, the trap #5 vector put back */
void free_screens(uint8_t *image)
{
    gemdos_mfree(image, be32(image + SCREEN_BACK_BLOCK));
    remove_swap_trap(image);
}
