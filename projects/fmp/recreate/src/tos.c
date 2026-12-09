/* The original's XBIOS / GEMDOS bindings (modules os_xbios and os_file), verified against the original by
 * test/test_catalog.py (gen_batch13.py): each passes its arguments to one call, in the order the call takes
 * them, and returns its d0. */
#include "machine.h"
#include "tos.h"
#include "misc.h"
#include "cursor.h"

int32_t xbios_physbase(uint8_t *image) { return tos_physbase(image); }
int32_t bios_setexc(uint8_t *image, int16_t number, uint32_t vector) { return tos_setexc(image, number, vector); }
int32_t xbios_logbase(uint8_t *image) { return tos_logbase(image); }
int32_t xbios_getrez(uint8_t *image) { return tos_getrez(image); }
int32_t xbios_setscreen(uint8_t *image, uint32_t log, uint32_t phys, int16_t rez) { return tos_setscreen(image, log, phys, rez); }
int32_t xbios_setpalette(uint8_t *image, uint32_t table) { return tos_setpalette(image, table); }
int32_t xbios_setcolor(uint8_t *image, int16_t index, int16_t colour) { return tos_setcolor(image, index, colour); }
int32_t gemdos_malloc_largest(uint8_t *image) { return tos_malloc(image, MALLOC_LARGEST_FREE); }
int32_t gemdos_malloc(uint8_t *image, uint32_t size) { return tos_malloc(image, size); }
int32_t gemdos_mfree(uint8_t *image, uint32_t block) { return tos_mfree(image, block); }
int32_t gemdos_fgetdta(uint8_t *image) { return tos_fgetdta(image); }
int32_t gemdos_fsfirst(uint8_t *image, uint32_t pattern, int16_t attr) { return tos_fsfirst(image, pattern, attr); }
int32_t gemdos_fsnext(uint8_t *image) { return tos_fsnext(image); }
int32_t gemdos_mshrink(uint8_t *image, uint32_t block, uint32_t size) { return tos_mshrink(image, block, size); }
int32_t xbios_vsync(uint8_t *image) { return tos_vsync(image); }
int32_t gemdos_super(uint8_t *image, uint32_t stack) { return tos_super(image, stack); }
int32_t xbios_random(uint8_t *image) { return tos_random(image); }
int32_t gemdos_fdelete(uint8_t *image, uint32_t name) { return tos_fdelete(image, name); }
int32_t gemdos_fseek(uint8_t *image, uint32_t offset, int16_t handle, int16_t mode) { return tos_fseek(image, offset, handle, mode); }
/* the bindings no code calls, to calls the kit has no model for (verified on a declared call: their frames and d0) */
/* $27994 */
int32_t gemdos_fattrib(uint8_t *image, uint32_t name, int16_t wflag, int16_t attrib)
{
    return tos_fattrib(image, name, wflag, attrib);
}
/* $279B6 */
int32_t gemdos_fdup(uint8_t *image, int16_t handle)
{
    return tos_fdup(image, handle);
}
/* $279CE */
int32_t gemdos_fforce(uint8_t *image, int16_t standard, int16_t other)
{
    return tos_fforce(image, standard, other);
}
/* $277A6 */
int32_t xbios_initmous(uint8_t *image, int16_t type, uint32_t param, uint32_t vector)
{
    return tos_initmous(image, type, param, vector);
}
/* $27934 */
int32_t xbios_xbtimer(uint8_t *image, int16_t timer, int16_t control, int16_t data, uint32_t vector)
{
    return tos_xbtimer(image, timer, control, data, vector);
}
/* $28B0A: XBIOS 8 Floprd(buffer, filler -- unused, drive, sector, track, side, count) */
int32_t xbios_floprd(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track, int16_t side,
                     int16_t count)
{
    return tos_floprd(image, buffer, filler, device, sector, track, side, count);
}
/* $28B3C: XBIOS 9 Flopwr, Floprd's frame */
int32_t xbios_flopwr(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track, int16_t side,
                     int16_t count)
{
    return tos_flopwr(image, buffer, filler, device, sector, track, side, count);
}
/* $28B6E: XBIOS 10 Flopfmt(buffer, filler, drive, sectors per track, track, side, interleave, magic, virgin) */
int32_t xbios_flopfmt(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sectors, int16_t track, int16_t side,
                      int16_t interleave, uint32_t magic, int16_t virgin)
{
    return tos_flopfmt(image, buffer, filler, device, sectors, track, side, interleave, magic, virgin);
}
/* $279EA: the new name passed as the low byte of its word, zero-extended (move.b 15(a5): the binding's own oddity) */
int32_t gemdos_frename(uint8_t *image, int16_t zero, uint32_t old_name, int16_t new_name)
{
    return tos_frename(image, zero, old_name, (uint8_t)new_name);
}

int32_t gemdos_fcreate(uint8_t *image, uint32_t name, int16_t attr) { return tos_fcreate(image, name, attr); }
int32_t gemdos_fopen(uint8_t *image, uint32_t name, int16_t mode) { return tos_fopen(image, name, mode); }
int32_t gemdos_fclose(uint8_t *image, int16_t handle) { return tos_fclose(image, handle); }
/* the buffer before the count, where Fread takes the count first */
int32_t gemdos_fread(uint8_t *image, int16_t handle, uint32_t buffer, uint32_t count) { return tos_fread(image, handle, count, buffer); }
int32_t gemdos_fwrite(uint8_t *image, int16_t handle, uint32_t buffer, uint32_t count) { return tos_fwrite(image, handle, count, buffer); }

/* the second set, in a later module, with Fread's own argument order */
int32_t gemdos_fcreate_alt(uint8_t *image, uint32_t name, int16_t attr) { return tos_fcreate(image, name, attr); }
int32_t gemdos_fopen_alt(uint8_t *image, uint32_t name, int16_t mode) { return tos_fopen(image, name, mode); }
int32_t gemdos_fclose_alt(uint8_t *image, int16_t handle) { return tos_fclose(image, handle); }
int32_t gemdos_fread_alt(uint8_t *image, int16_t handle, uint32_t count, uint32_t buffer) { return tos_fread(image, handle, count, buffer); }
int32_t gemdos_fwrite_alt(uint8_t *image, int16_t handle, uint32_t count, uint32_t buffer) { return tos_fwrite(image, handle, count, buffer); }
int32_t gemdos_fdelete_alt(uint8_t *image, uint32_t name) { return tos_fdelete(image, name); }

/* the AmigaDOS-style layer: its handles are GEMDOS's plus one (the long's low word, less one, as a word) */
static int16_t gemdos_handle(uint32_t handle) { return (int16_t)((uint16_t)handle - 1); }
/* $28BA8: Open(name, mode) -- Fopen (an existing file) or Fcreate (a new one), both with 0; any other mode fails.
 * The handle plus one, or 0 when the call failed */
int32_t dos_open(uint8_t *image, uint32_t name, int32_t mode)
{
    int32_t handle = mode == DOS_MODE_OLDFILE ? tos_fopen(image, name, 0) : mode == DOS_MODE_NEWFILE ? tos_fcreate(image, name, 0) : -1;
    return handle < 0 ? 0 : handle + 1;
}
int32_t dos_close(uint8_t *image, uint32_t handle) { return tos_fclose(image, gemdos_handle(handle)); }

#ifndef FMP_TARGET
/* the routines the game hands Supexec, by entry, and their C, image-model or native (off target the call runs it) */
static const struct { uint32_t entry; void (*routine)(uint8_t *image); void (*native)(void); } supexec_routines[] = {
    {INSTALL_TIMER_C_SV, 0, install_timer_c_sv}, {REMOVE_TIMER_C_SV, 0, remove_timer_c_sv},
    {INSTALL_MOUSE_VBL_SV, 0, install_mouse_vbl_sv}, {REMOVE_MOUSE_VBL_SV, 0, remove_mouse_vbl_sv},
};
#endif

/* $2791C: XBIOS Supexec(routine) -- the routine run in supervisor mode; its d0 back. Off target only a routine
 * whose C exists can run: any other is refused (0) */
int32_t xbios_supexec(uint8_t *image, uint32_t routine)
{
#ifdef FMP_TARGET
    return tos_supexec(image, routine);
#else
    for (unsigned n = 0; n < sizeof supexec_routines / sizeof supexec_routines[0]; n++)
        if (supexec_routines[n].entry == routine)
            return supexec_routines[n].native ? SUPEXEC_NATIVE(routine, supexec_routines[n].native)
                                              : SUPEXEC(image, routine, supexec_routines[n].routine);
    return os_refused(0);
#endif
}
int32_t dos_read(uint8_t *image, uint32_t handle, uint32_t count, uint32_t buffer)
{
    return tos_fread(image, gemdos_handle(handle), count, buffer);
}
int32_t dos_write(uint8_t *image, uint32_t handle, uint32_t count, uint32_t buffer)
{
    return tos_fwrite(image, gemdos_handle(handle), count, buffer);
}

/* ---- the trap stubs: TRAP #1 / #13 / #14 with the caller's stacked words (the function number first) ----
 * The original parks a1, a2 and its return address at TOS_TRAP_SAVE around the trap and reads them straight back
 * (project.toml's trap_save_bands: no other code reads them, and the differential leaves them out); the C reaches the
 * call through the project's tos_* helpers instead, decoding the words in the frame order those helpers push. A call
 * the helpers do not carry is refused: off target the oracle refuses it too (no model); a declared call (kit os.h,
 * "DECLARED CALLS") is not served here, since a stub cannot know how many words its caller stacked; on target TOS's
 * own answer to an unknown function. */
#ifdef FMP_TARGET
#define TOS_STUB_REFUSED(trap)  ((void)(trap), TOS_EINVFN)
#else
#define TOS_STUB_REFUSED(trap)  ((void)(trap), os_refused(0))
#endif

/* the long at words[at], words[at + 1] (high word first, as the frame holds it) */
static uint32_t frame_long(const uint16_t *words, unsigned at)
{
    return (uint32_t)words[at] << 16 | words[at + 1];
}

/* $27A10: GEMDOS */
int32_t gemdos_trap(uint8_t *image, uint16_t function, const uint16_t *args)
{
    switch (function) {
    case GEMDOS_CCONWS:  return tos_cconws(image, frame_long(args, 0));
    case GEMDOS_SUPER:   return tos_super(image, frame_long(args, 0));
    case GEMDOS_FGETDTA: return tos_fgetdta(image);
    case GEMDOS_FCREATE: return tos_fcreate(image, frame_long(args, 0), (int16_t)args[2]);
    case GEMDOS_FOPEN:   return tos_fopen(image, frame_long(args, 0), (int16_t)args[2]);
    case GEMDOS_FCLOSE:  return tos_fclose(image, (int16_t)args[0]);
    case GEMDOS_FREAD:   return tos_fread(image, (int16_t)args[0], frame_long(args, 1), frame_long(args, 3));
    case GEMDOS_FWRITE:  return tos_fwrite(image, (int16_t)args[0], frame_long(args, 1), frame_long(args, 3));
    case GEMDOS_FDELETE: return tos_fdelete(image, frame_long(args, 0));
    case GEMDOS_FSEEK:   return tos_fseek(image, frame_long(args, 0), (int16_t)args[2], (int16_t)args[3]);
    case GEMDOS_MALLOC:  return tos_malloc(image, frame_long(args, 0));
    case GEMDOS_MFREE:   return tos_mfree(image, frame_long(args, 0));
    case GEMDOS_MSHRINK: return tos_mshrink(image, frame_long(args, 1), frame_long(args, 3));   /* args[0]: the 0 word */
    case GEMDOS_FSFIRST: return tos_fsfirst(image, frame_long(args, 0), (int16_t)args[2]);
    case GEMDOS_FSNEXT:  return tos_fsnext(image);
    default:             return TOS_STUB_REFUSED(TRAP_GEMDOS);
    }
}

/* $27A38: BIOS */
int32_t bios_trap(uint8_t *image, uint16_t function, const uint16_t *args)
{
    switch (function) {
    case BIOS_SETEXC: return tos_setexc(image, (int16_t)args[0], frame_long(args, 1));
    default:          return TOS_STUB_REFUSED(TRAP_BIOS);
    }
}

/* $27A60: XBIOS */
int32_t xbios_trap(uint8_t *image, uint16_t function, const uint16_t *args)
{
    switch (function) {
    case XBIOS_PHYSBASE:   return tos_physbase(image);
    case XBIOS_LOGBASE:    return tos_logbase(image);
    case XBIOS_GETREZ:     return tos_getrez(image);
    case XBIOS_SETSCREEN:  return tos_setscreen(image, frame_long(args, 0), frame_long(args, 2), (int16_t)args[4]);
    case XBIOS_SETPALETTE: return tos_setpalette(image, frame_long(args, 0));
    case XBIOS_SETCOLOR:   return tos_setcolor(image, (int16_t)args[0], (int16_t)args[1]);
    case XBIOS_KEYTBL:     return tos_keytbl(image, frame_long(args, 0), frame_long(args, 2), frame_long(args, 4));
    case XBIOS_RANDOM:     return tos_random(image);
    case XBIOS_VSYNC:      return tos_vsync(image);
    case XBIOS_SUPEXEC:    return xbios_supexec(image, frame_long(args, 0));
    default:               return TOS_STUB_REFUSED(TRAP_XBIOS);
    }
}
