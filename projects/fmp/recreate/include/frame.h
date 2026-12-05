/* Frame-local arrays a reconstruction hands to other functions by address. */
#ifndef FMP_FRAME_H
#define FMP_FRAME_H

#include <stdint.h>

/* The original keeps such an array in its link a5 frame and passes its address down; the callees reach it
 * through `image` like any other address. On target (image base 0) a C array on the stack is exactly that.
 * On the host the image is a buffer apart from the C stack, so the array is carved out of the image's own
 * stack band instead -- the band the differential leaves out, where the original's frame lives too -- and
 * given back when the declaring block ends (GCC's cleanup attribute), so nested frames stack as calls do.
 * Neither side's bytes there are compared: what the callees produce from them is. */
#ifdef FMP_TARGET
#define FRAME_ARRAY(name, bytes)                                                  \
    uint16_t name##_storage[((bytes) + 1u) / 2u];                                 \
    const uint32_t name = (uint32_t)(unsigned long)name##_storage
#else
#define FRAME_BAND_TOP      0xfff00u   /* emu.STACK_TOP: the host image's stack band runs down from here ... */
#define FRAME_BAND_BOTTOM   0xff000u   /* ... to emu.STACK_GUARD_LO, below which the differential compares */
extern uint32_t g_frame_top;
uint32_t frame_carve(uint32_t bytes);    /* src/frame.c: aborts rather than run below the band */
static inline void frame_release(const uint32_t *saved) { g_frame_top = *saved; }
#define FRAME_ARRAY(name, bytes)                                                  \
    __attribute__((cleanup(frame_release))) const uint32_t name##_saved = g_frame_top; \
    const uint32_t name = frame_carve(bytes)
#endif

#endif
