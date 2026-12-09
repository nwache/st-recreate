/* The TOS calls the reconstruction makes, one typed helper per call. On the host each is the kit's model
 * (os.h), the one the oracle services the original's trap with, so both sides see the same answers and
 * the harness compares the same event, heap and file-table state. On target (FMP_TARGET) each builds the
 * call's word frame -- the function number, then the arguments as GEMDOS / XBIOS take them -- and
 * atari/splice/tos_trap.S pushes it and traps.
 *
 * The original reaches TOS through three stubs (gemdos_trap $27A10, bios_trap, xbios_trap) that park a1,
 * a2 and the return address in TOS_TRAP_SAVE around the trap; nothing else reads those 12 bytes, and the
 * C, which does not use the stubs, leaves them alone: project.toml declares the band (trap_save_bands), which
 * the differential and test_splice leave out. */
#ifndef FMP_TOS_H
#define FMP_TOS_H

#include <stdint.h>

#include "addrs.h"
#include "world_state.h"         /* zero_base, for LOW_MEMORY */

/* low memory: the exception vectors (Timer A's at $134) and the TOS system variables ($400 up), at the same address
 * wherever the program loads, so native code reads them from 0 (the kit's sched_poll calls take it as their `image`) */
#define LOW_MEMORY          zero_base()
#define TOS_TRAP_SAVE       FMP_ADDR(0x2a60cu)   /* the stubs' a1, a2, return address */
#define TOS_TRAP_SAVE_BYTES 12

#define GEMDOS_CCONWS       0x09
#define GEMDOS_SUPER        0x20
#define GEMDOS_FCREATE      0x3c
#define GEMDOS_FOPEN        0x3d
#define GEMDOS_FCLOSE       0x3e
#define GEMDOS_FREAD        0x3f
#define GEMDOS_FWRITE       0x40
#define GEMDOS_FDELETE      0x41
#define GEMDOS_FSEEK        0x42
#define GEMDOS_MALLOC       0x48
#define GEMDOS_MFREE        0x49
#define GEMDOS_FGETDTA      0x2f
#define GEMDOS_FSFIRST      0x4e
#define GEMDOS_FSNEXT       0x4f
#define XBIOS_KEYTBL        0x10
#define GEMDOS_MSHRINK      0x4a
#define GEMDOS_PTERM0       0x00
#define GEMDOS_FATTRIB      0x43                 /* the declared calls (kit os.h, "DECLARED CALLS"): no model, ... */
#define GEMDOS_FDUP         0x45
#define GEMDOS_FFORCE       0x46
#define GEMDOS_FRENAME      0x56
#define GEMDOS_PEXEC        0x4b                 /* ... declarable in mode 0 alone (os.h, os_declared_frame_ok) ... */
#define PEXEC_LOAD_GO       0                    /* Pexec's mode: load the program and run it as a child */
#define XBIOS_INITMOUS      0
#define XBIOS_FLOPRD        8
#define XBIOS_FLOPWR        9
#define XBIOS_FLOPFMT       10
#define XBIOS_XBTIMER       0x1f                 /* ... the bindings that reach them are verified on a case's declared result */
#define TRAP_GEMDOS         1                    /* the trap numbers a declared call names */
#define TRAP_BIOS           13
#define TRAP_XBIOS          14
#define BIOS_SETEXC         5
#define XBIOS_PHYSBASE      2
#define XBIOS_LOGBASE       3
#define XBIOS_GETREZ        4
#define XBIOS_SETSCREEN     5
#define XBIOS_SETPALETTE    6
#define XBIOS_SETCOLOR      7
#define XBIOS_RANDOM        0x11
#define XBIOS_VSYNC         0x25
#define XBIOS_SUPEXEC       0x26
#define MALLOC_LARGEST_FREE 0xffffffffu          /* Malloc(-1): the largest free block's size (os.h's
                                                   * OS_MALLOC_LARGEST_FREE, which a target build cannot include) */

#ifdef FMP_TARGET
/* tos_trap.S: the `words` words at `frame` pushed so frame[0] (the function number) is lowest, the trap, d0
 * back; d2/a2, which TOS may destroy and GCC keeps live across a call, saved around it. */
int32_t fmp_gemdos(const uint16_t *frame, uint32_t words);
int32_t fmp_xbios(const uint16_t *frame, uint32_t words);
int32_t fmp_bios(const uint16_t *frame, uint32_t words);
#define TOS_LONG(value)     (uint16_t)((uint32_t)(value) >> 16), (uint16_t)(value)
#define TOS_CALL(trap, ...) __extension__({ const uint16_t frame_[] = {__VA_ARGS__}; trap(frame_, sizeof frame_ / sizeof frame_[0]); })
/* a call with no model in the kit: on target the real trap, the same frame */
#define TOS_DECLARED(trap_no, trap, ...) TOS_CALL(trap, __VA_ARGS__)

static inline int32_t tos_vsync(uint8_t *image)    { (void)image; return TOS_CALL(fmp_xbios, XBIOS_VSYNC); }
static inline int32_t tos_supexec(uint8_t *image, uint32_t routine)
{ (void)image; return TOS_CALL(fmp_xbios, XBIOS_SUPEXEC, TOS_LONG(routine)); }
/* Supexec(routine) on target: the trap, with the routine's entry -- the original's, or its splice stub to the C */
#define SUPEXEC(image, entry, c_routine) ((void)(c_routine), tos_supexec(image, entry))
/* ...and of a native routine (no image), the same trap */
#define SUPEXEC_NATIVE(entry, c_routine) ((void)(c_routine), tos_supexec(LEGACY_IMAGE, entry))
static inline int32_t tos_random(uint8_t *image)   { (void)image; return TOS_CALL(fmp_xbios, XBIOS_RANDOM); }
static inline int32_t tos_physbase(uint8_t *image) { (void)image; return TOS_CALL(fmp_xbios, XBIOS_PHYSBASE); }
static inline int32_t tos_setexc(uint8_t *image, int16_t number, uint32_t vector)
{ (void)image; return TOS_CALL(fmp_bios, BIOS_SETEXC, (uint16_t)number, TOS_LONG(vector)); }
static inline int32_t tos_logbase(uint8_t *image)  { (void)image; return TOS_CALL(fmp_xbios, XBIOS_LOGBASE); }
static inline int32_t tos_getrez(uint8_t *image)   { (void)image; return TOS_CALL(fmp_xbios, XBIOS_GETREZ); }
static inline int32_t tos_setscreen(uint8_t *image, uint32_t log, uint32_t phys, int16_t rez)
{ (void)image; return TOS_CALL(fmp_xbios, XBIOS_SETSCREEN, TOS_LONG(log), TOS_LONG(phys), (uint16_t)rez); }
static inline int32_t tos_setpalette(uint8_t *image, uint32_t table)
{ (void)image; return TOS_CALL(fmp_xbios, XBIOS_SETPALETTE, TOS_LONG(table)); }
static inline int32_t tos_setcolor(uint8_t *image, int16_t index, int16_t colour)
{ (void)image; return TOS_CALL(fmp_xbios, XBIOS_SETCOLOR, (uint16_t)index, (uint16_t)colour); }
static inline int32_t tos_malloc(uint8_t *image, uint32_t size)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_MALLOC, TOS_LONG(size)); }
static inline int32_t tos_mfree(uint8_t *image, uint32_t block)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_MFREE, TOS_LONG(block)); }
static inline int32_t tos_fgetdta(uint8_t *image) { (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FGETDTA); }
static inline int32_t tos_fsfirst(uint8_t *image, uint32_t pattern, int16_t attr)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FSFIRST, TOS_LONG(pattern), (uint16_t)attr); }
static inline int32_t tos_fsnext(uint8_t *image) { (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FSNEXT); }
static inline int32_t tos_keytbl(uint8_t *image, uint32_t unshift, uint32_t shift, uint32_t caps)
{ (void)image; return TOS_CALL(fmp_xbios, XBIOS_KEYTBL, TOS_LONG(unshift), TOS_LONG(shift), TOS_LONG(caps)); }
static inline int32_t tos_mshrink(uint8_t *image, uint32_t block, uint32_t size)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_MSHRINK, 0, TOS_LONG(block), TOS_LONG(size)); }
static inline void tos_pterm0(uint8_t *image)      { (void)image; TOS_CALL(fmp_gemdos, GEMDOS_PTERM0); }
static inline int32_t tos_super(uint8_t *image, uint32_t stack)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_SUPER, TOS_LONG(stack)); }
static inline int32_t tos_fcreate(uint8_t *image, uint32_t name, int16_t attr)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FCREATE, TOS_LONG(name), (uint16_t)attr); }
static inline int32_t tos_cconws(uint8_t *image, uint32_t text) { (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_CCONWS, TOS_LONG(text)); }
static inline int32_t tos_fopen(uint8_t *image, uint32_t name, int16_t mode)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FOPEN, TOS_LONG(name), (uint16_t)mode); }
static inline int32_t tos_fclose(uint8_t *image, int16_t handle)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FCLOSE, (uint16_t)handle); }
static inline int32_t tos_fread(uint8_t *image, int16_t handle, uint32_t count, uint32_t buffer)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FREAD, (uint16_t)handle, TOS_LONG(count), TOS_LONG(buffer)); }
static inline int32_t tos_fwrite(uint8_t *image, int16_t handle, uint32_t count, uint32_t buffer)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FWRITE, (uint16_t)handle, TOS_LONG(count), TOS_LONG(buffer)); }
static inline int32_t tos_fdelete(uint8_t *image, uint32_t name)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FDELETE, TOS_LONG(name)); }
static inline int32_t tos_fseek(uint8_t *image, uint32_t offset, int16_t handle, int16_t mode)
{ (void)image; return TOS_CALL(fmp_gemdos, GEMDOS_FSEEK, TOS_LONG(offset), (uint16_t)handle, (uint16_t)mode); }
#else
#include "os.h"

#define TOS_LONG(value)     (uint16_t)((uint32_t)(value) >> 16), (uint16_t)(value)
/* a call with no model in the kit, off target: the case's declared call (os.h, "DECLARED CALLS"), the frame's words
 * after the function number logged and the declared d0 back -- or a refusal when the case declared another call */
#define TOS_DECLARED(trap_no, trap, function, ...) \
    __extension__({ const uint16_t frame_[] = {__VA_ARGS__}; os_declared_call(trap_no, function, frame_, sizeof frame_ / sizeof frame_[0]); })

/* The video calls and Vsync are ordered events with no image effect; the shim answers them, Physbase,
 * Logbase and Getrez with the d0 it leaves for a call with no result: 0, or OS_SCREEN_BASE. */
static inline int32_t tos_vsync(uint8_t *image)    { (void)image; os_vsync(); return 0; }
/* Supexec(routine) off target: the oracle runs the routine in place (its rts back to the caller, no event), so
 * the C runs the routine's C; d0 is the routine's, which no ported caller reads */
#define SUPEXEC(image, entry, c_routine) __extension__({ (void)(entry); c_routine(image); (int32_t)0; })
#define SUPEXEC_NATIVE(entry, c_routine) __extension__({ (void)(entry); c_routine(); (int32_t)0; })
static inline int32_t tos_random(uint8_t *image)   { return (int32_t)os_random(image); }
static inline int32_t tos_physbase(uint8_t *image) { (void)image; return OS_SCREEN_BASE; }
/* Setexc: the old vector back, the new one stored unless -1 (os.h's os_setexc; 0 when it refuses) */
static inline int32_t tos_setexc(uint8_t *image, int16_t number, uint32_t vector)
{
    uint32_t old = 0;
    os_setexc(image, (uint16_t)number, vector, &old);
    return (int32_t)old;
}
static inline int32_t tos_logbase(uint8_t *image)  { (void)image; return OS_SCREEN_BASE; }
static inline int32_t tos_getrez(uint8_t *image)   { (void)image; return 0; }
static inline int32_t tos_setscreen(uint8_t *image, uint32_t log, uint32_t phys, int16_t rez)
{ (void)image; os_setscreen(log, phys, rez); return 0; }
static inline int32_t tos_setpalette(uint8_t *image, uint32_t table) { (void)image; os_setpalette(table); return 0; }
static inline int32_t tos_setcolor(uint8_t *image, int16_t index, int16_t colour)
{ (void)image; os_setcolor(index, colour); return 0; }
static inline int32_t tos_malloc(uint8_t *image, uint32_t size) { (void)image; return (int32_t)os_malloc(size); }
/* Mfree and Mshrink succeed and change no byte; each is logged (OS_EVENT_MFREE, OS_EVENT_MSHRINK) */
static inline int32_t tos_mfree(uint8_t *image, uint32_t block) { (void)image; os_mfree(block); return 0; }
/* the directory search and the keyboard tables: os.h's models (a search's refusal answers -1) */
static inline int32_t tos_fgetdta(uint8_t *image) { (void)image; return (int32_t)os_fgetdta(); }
static inline int32_t tos_fsfirst(uint8_t *image, uint32_t pattern, int16_t attr) { return os_fsfirst(image, pattern, (uint16_t)attr); }
static inline int32_t tos_fsnext(uint8_t *image) { return os_fsnext(image); }
static inline int32_t tos_keytbl(uint8_t *image, uint32_t unshift, uint32_t shift, uint32_t caps)
{ return (int32_t)os_keytbl(image, unshift, shift, caps); }
static inline int32_t tos_mshrink(uint8_t *image, uint32_t block, uint32_t size)
{ (void)image; os_mshrink(block, size); return 0; }
/* Pterm0: the process ended with code 0 (the kit's oracle models Pterm, not Pterm0: no case reaches it) */
static inline void tos_pterm0(uint8_t *image)      { (void)image; os_pterm(0); }
static inline int32_t tos_super(uint8_t *image, uint32_t stack)
{
    uint32_t result = 0;
    (void)image;
    os_super(stack, &result);
    return (int32_t)result;
}
static inline int32_t tos_fcreate(uint8_t *image, uint32_t name, int16_t attr) { (void)attr; return os_fcreate(image, name); }
/* Cconws: the string's bytes to the console, an event each, up to its NUL; the count back (the shim's cconws) */
static inline int32_t tos_cconws(uint8_t *image, uint32_t text)
{
    int32_t count = 0;
    for (; image[text + (uint32_t)count]; count++)
        os_cconout(image[text + (uint32_t)count]);
    return count;
}
static inline int32_t tos_fopen(uint8_t *image, uint32_t name, int16_t mode)   { (void)mode; return os_fopen(image, name); }
static inline int32_t tos_fclose(uint8_t *image, int16_t handle) { return os_fclose(image, (uint16_t)handle); }
static inline int32_t tos_fread(uint8_t *image, int16_t handle, uint32_t count, uint32_t buffer)
{ return os_fread(image, (uint16_t)handle, count, buffer); }
static inline int32_t tos_fwrite(uint8_t *image, int16_t handle, uint32_t count, uint32_t buffer)
{ return os_fwrite(image, (uint16_t)handle, count, buffer); }
static inline int32_t tos_fdelete(uint8_t *image, uint32_t name) { return os_fdelete(image, name); }
static inline int32_t tos_fseek(uint8_t *image, uint32_t offset, int16_t handle, int16_t mode)
{ return os_fseek(image, offset, (uint16_t)handle, (uint16_t)mode); }
#endif

/* the calls with no model: on target a trap, off target a declared call; the frame as each binding pushes it */
static inline int32_t tos_fattrib(uint8_t *image, uint32_t name, int16_t wflag, int16_t attrib)
{ (void)image; return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_FATTRIB, TOS_LONG(name), (uint16_t)wflag, (uint16_t)attrib); }
static inline int32_t tos_fdup(uint8_t *image, int16_t handle)
{ (void)image; return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_FDUP, (uint16_t)handle); }
static inline int32_t tos_fforce(uint8_t *image, int16_t standard, int16_t other)
{ (void)image; return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_FFORCE, (uint16_t)standard, (uint16_t)other); }
static inline int32_t tos_frename(uint8_t *image, int16_t zero, uint32_t old_name, uint16_t new_name)
{ (void)image; return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_FRENAME, (uint16_t)zero, TOS_LONG(old_name), new_name); }
static inline int32_t tos_pexec(uint8_t *image, int16_t mode, uint32_t name, uint32_t cmdline, uint32_t env)
{ (void)image; return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_PEXEC, (uint16_t)mode, TOS_LONG(name), TOS_LONG(cmdline), TOS_LONG(env)); }
static inline int32_t tos_initmous(uint8_t *image, int16_t type, uint32_t param, uint32_t vector)
{ (void)image; return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_INITMOUS, (uint16_t)type, TOS_LONG(param), TOS_LONG(vector)); }
static inline int32_t tos_floprd(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track,
                                 int16_t side, int16_t count)
{
    (void)image;
    return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_FLOPRD, TOS_LONG(buffer), TOS_LONG(filler), (uint16_t)device, (uint16_t)sector,
                        (uint16_t)track, (uint16_t)side, (uint16_t)count);
}
static inline int32_t tos_flopwr(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track,
                                 int16_t side, int16_t count)
{
    (void)image;
    return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_FLOPWR, TOS_LONG(buffer), TOS_LONG(filler), (uint16_t)device, (uint16_t)sector,
                        (uint16_t)track, (uint16_t)side, (uint16_t)count);
}
static inline int32_t tos_flopfmt(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sectors, int16_t track,
                                  int16_t side, int16_t interleave, uint32_t magic, int16_t virgin)
{
    (void)image;
    return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_FLOPFMT, TOS_LONG(buffer), TOS_LONG(filler), (uint16_t)device, (uint16_t)sectors,
                        (uint16_t)track, (uint16_t)side, (uint16_t)interleave, TOS_LONG(magic), (uint16_t)virgin);
}
static inline int32_t tos_xbtimer(uint8_t *image, int16_t timer, int16_t control, int16_t data, uint32_t vector)
{
    (void)image;
    return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_XBTIMER, (uint16_t)timer, (uint16_t)control, (uint16_t)data, TOS_LONG(vector));
}

/* ---- the original's bindings (src/tos.c) ---- */
int32_t xbios_physbase(uint8_t *image);                                                 /* $277C6 */
int32_t bios_setexc(uint8_t *image, int16_t number, uint32_t vector);                   /* $278EC */
int32_t xbios_logbase(uint8_t *image);                                                  /* $277DA */
int32_t xbios_getrez(uint8_t *image);                                                   /* $277EE */
int32_t xbios_setscreen(uint8_t *image, uint32_t log, uint32_t phys, int16_t rez);     /* $27802 */
int32_t xbios_setpalette(uint8_t *image, uint32_t table);                               /* $27824 */
int32_t xbios_setcolor(uint8_t *image, int16_t index, int16_t colour);                  /* $2783C */
int32_t gemdos_malloc_largest(uint8_t *image);                                          /* $27858 */
int32_t gemdos_malloc(uint8_t *image, uint32_t size);                                   /* $27870 */
int32_t gemdos_mfree(uint8_t *image, uint32_t block);                                   /* $27888 */
int32_t gemdos_fgetdta(uint8_t *image);                                                 /* $28C74 */
int32_t gemdos_fsfirst(uint8_t *image, uint32_t pattern, int16_t attr);                 /* $28C88 */
int32_t gemdos_fsnext(uint8_t *image);                                                  /* $28CA4 */
int32_t gemdos_mshrink(uint8_t *image, uint32_t block, uint32_t size);                  /* $278A0 */
int32_t xbios_vsync(uint8_t *image);                                                    /* $278C0 */
int32_t gemdos_super(uint8_t *image, uint32_t stack);                                   /* $278D4 */
int32_t xbios_random(uint8_t *image);                                                   /* $27908 */
int32_t gemdos_fdelete(uint8_t *image, uint32_t name);                                  /* $2795A */
int32_t gemdos_fseek(uint8_t *image, uint32_t offset, int16_t handle, int16_t mode);   /* $27972 */
int32_t gemdos_fcreate(uint8_t *image, uint32_t name, int16_t attr);                    /* $289CA */
int32_t gemdos_fopen(uint8_t *image, uint32_t name, int16_t mode);                      /* $289E6 */
int32_t gemdos_fclose(uint8_t *image, int16_t handle);                                  /* $28A02 */
int32_t gemdos_fread(uint8_t *image, int16_t handle, uint32_t buffer, uint32_t count);  /* $28A1A */
int32_t gemdos_fwrite(uint8_t *image, int16_t handle, uint32_t buffer, uint32_t count); /* $28A3C */
int32_t gemdos_fcreate_alt(uint8_t *image, uint32_t name, int16_t attr);                /* $28A5E */
int32_t gemdos_fopen_alt(uint8_t *image, uint32_t name, int16_t mode);                  /* $28A7A */
int32_t gemdos_fclose_alt(uint8_t *image, int16_t handle);                              /* $28A96 */
int32_t gemdos_fread_alt(uint8_t *image, int16_t handle, uint32_t count, uint32_t buffer);   /* $28AAE */
int32_t gemdos_fwrite_alt(uint8_t *image, int16_t handle, uint32_t count, uint32_t buffer);  /* $28AD0 */
int32_t gemdos_fdelete_alt(uint8_t *image, uint32_t name);                              /* $28AF2 */
#define DOS_MODE_OLDFILE    1005                 /* AmigaDOS Open modes: an existing file, Fopen ... */
#define DOS_MODE_NEWFILE    1006                 /* ... or a new one, Fcreate */
int32_t dos_open(uint8_t *image, uint32_t name, int32_t mode);                          /* $28BA8 */
int32_t xbios_supexec(uint8_t *image, uint32_t routine);                                /* $2791C */
int32_t gemdos_fattrib(uint8_t *image, uint32_t name, int16_t wflag, int16_t attrib);    /* $27994 */
int32_t gemdos_fdup(uint8_t *image, int16_t handle);                                     /* $279B6 */
int32_t gemdos_fforce(uint8_t *image, int16_t standard, int16_t other);                  /* $279CE */
int32_t gemdos_frename(uint8_t *image, int16_t zero, uint32_t old_name, int16_t new_name);   /* $279EA */
int32_t xbios_initmous(uint8_t *image, int16_t type, uint32_t param, uint32_t vector);   /* $277A6 */
int32_t xbios_xbtimer(uint8_t *image, int16_t timer, int16_t control, int16_t data, uint32_t vector);   /* $27934 */
int32_t xbios_floprd(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track, int16_t side,
                     int16_t count);                                                    /* $28B0A */
int32_t xbios_flopwr(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track, int16_t side,
                     int16_t count);                                                    /* $28B3C */
int32_t xbios_flopfmt(uint8_t *image, uint32_t buffer, uint32_t filler, int16_t device, int16_t sectors, int16_t track, int16_t side,
                      int16_t interleave, uint32_t magic, int16_t virgin);              /* $28B6E */
int32_t gemdos_trap(uint8_t *image, uint16_t function, const uint16_t *args);           /* $27A10 */
int32_t bios_trap(uint8_t *image, uint16_t function, const uint16_t *args);             /* $27A38 */
int32_t xbios_trap(uint8_t *image, uint16_t function, const uint16_t *args);            /* $27A60 */
#define TOS_EINVFN          (-32)                /* TOS's answer to a function number it does not know */
int32_t dos_close(uint8_t *image, uint32_t handle);                                     /* $28C0C */
int32_t dos_read(uint8_t *image, uint32_t handle, uint32_t count, uint32_t buffer);     /* $28C28 */
int32_t dos_write(uint8_t *image, uint32_t handle, uint32_t count, uint32_t buffer);    /* $28C4E */

#endif
