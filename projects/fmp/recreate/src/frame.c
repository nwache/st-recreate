/* The host side of include/frame.h: frame arrays carved from the image's stack band. The ST build has
 * none (a frame array is a real stack array there) and never compiles this file. */
#ifndef FMP_TARGET
#include <stdio.h>
#include <stdlib.h>

#include "frame.h"

uint32_t g_frame_top = FRAME_BAND_TOP;

uint32_t frame_carve(uint32_t bytes)
{
    bytes = (bytes + 1u) & ~1u;
    if (g_frame_top - FRAME_BAND_BOTTOM < bytes) {
        fprintf(stderr, "frame_carve: %u bytes would run below the image's stack band\n", (unsigned)bytes);
        abort();
    }
    return g_frame_top -= bytes;
}
#endif
