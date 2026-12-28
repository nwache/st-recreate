/* The TOS calls the reconstruction makes, one typed helper per call: each builds the call's word frame -- the function
 * number, then the arguments as GEMDOS / XBIOS / BIOS take them (an address as a long) -- and atari/splice/tos_trap.S
 * pushes it and traps.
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
 * wherever the program loads, so the C reads them from 0 (the kit's sched_poll calls take it as their base) */
#define LOW_MEMORY          zero_base()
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

/* tos_trap.S: the `words` words at `frame` pushed so frame[0] (the function number) is lowest, the trap, d0
 * back; d2/a2, which TOS may destroy and GCC keeps live across a call, saved around it. */
int32_t fmp_gemdos(const uint16_t *frame, uint32_t words);
int32_t fmp_xbios(const uint16_t *frame, uint32_t words);
int32_t fmp_bios(const uint16_t *frame, uint32_t words);
#define TOS_LONG(value)     (uint16_t)((uint32_t)(value) >> 16), (uint16_t)(value)
#define TOS_CALL(trap, ...) __extension__({ const uint16_t frame_[] = {__VA_ARGS__}; trap(frame_, sizeof frame_ / sizeof frame_[0]); })
/* a call with no model in the kit: the real trap, the same frame */
#define TOS_DECLARED(trap_no, trap, ...) TOS_CALL(trap, __VA_ARGS__)

static inline int32_t tos_vsync(void)    { return TOS_CALL(fmp_xbios, XBIOS_VSYNC); }
static inline int32_t tos_supexec(uint32_t routine)
{ return TOS_CALL(fmp_xbios, XBIOS_SUPEXEC, TOS_LONG(routine)); }
/* Supexec(routine): the trap, with the routine's entry -- the original's, or its splice stub to the C */
#define SUPEXEC(entry, c_routine) ((void)(c_routine), tos_supexec(entry))
/* TOS's _hz_200 (LOW_MEMORY), the 200 Hz system clock, read in supervisor mode: the test builds' timer */
#define TOS_HZ_200          0x4bau
static inline int32_t tos_hz_200_sv(void) { return (int32_t)be32(LOW_MEMORY + TOS_HZ_200); }
static inline uint32_t tos_hz_200(void) { return (uint32_t)tos_supexec((uint32_t)(uintptr_t)tos_hz_200_sv); }
static inline int32_t tos_random(void)   { return TOS_CALL(fmp_xbios, XBIOS_RANDOM); }
static inline int32_t tos_physbase(void) { return TOS_CALL(fmp_xbios, XBIOS_PHYSBASE); }
static inline int32_t tos_setexc(int16_t number, uint32_t vector)
{ return TOS_CALL(fmp_bios, BIOS_SETEXC, (uint16_t)number, TOS_LONG(vector)); }
static inline int32_t tos_logbase(void)  { return TOS_CALL(fmp_xbios, XBIOS_LOGBASE); }
static inline int32_t tos_getrez(void)   { return TOS_CALL(fmp_xbios, XBIOS_GETREZ); }
static inline int32_t tos_setscreen(uint32_t log, uint32_t phys, int16_t rez)
{ return TOS_CALL(fmp_xbios, XBIOS_SETSCREEN, TOS_LONG(log), TOS_LONG(phys), (uint16_t)rez); }
static inline int32_t tos_setpalette(uint32_t table)
{ return TOS_CALL(fmp_xbios, XBIOS_SETPALETTE, TOS_LONG(table)); }
static inline int32_t tos_setcolor(int16_t index, int16_t colour)
{ return TOS_CALL(fmp_xbios, XBIOS_SETCOLOR, (uint16_t)index, (uint16_t)colour); }
static inline int32_t tos_malloc(uint32_t size)
{ return TOS_CALL(fmp_gemdos, GEMDOS_MALLOC, TOS_LONG(size)); }
static inline int32_t tos_mfree(uint32_t block)
{ return TOS_CALL(fmp_gemdos, GEMDOS_MFREE, TOS_LONG(block)); }
#define GEMDOS_DGETDRV      0x19
static inline int32_t tos_dgetdrv(void) { return TOS_CALL(fmp_gemdos, GEMDOS_DGETDRV); }   /* the release's: 0 is A: */
static inline int32_t tos_fgetdta(void) { return TOS_CALL(fmp_gemdos, GEMDOS_FGETDTA); }
static inline int32_t tos_fsfirst(uint32_t pattern, int16_t attr)
{ return TOS_CALL(fmp_gemdos, GEMDOS_FSFIRST, TOS_LONG(pattern), (uint16_t)attr); }
static inline int32_t tos_fsnext(void) { return TOS_CALL(fmp_gemdos, GEMDOS_FSNEXT); }
static inline int32_t tos_keytbl(uint32_t unshift, uint32_t shift, uint32_t caps)
{ return TOS_CALL(fmp_xbios, XBIOS_KEYTBL, TOS_LONG(unshift), TOS_LONG(shift), TOS_LONG(caps)); }
static inline int32_t tos_mshrink(uint32_t block, uint32_t size)
{ return TOS_CALL(fmp_gemdos, GEMDOS_MSHRINK, 0, TOS_LONG(block), TOS_LONG(size)); }
static inline void tos_pterm0(void)      { TOS_CALL(fmp_gemdos, GEMDOS_PTERM0); }
static inline int32_t tos_super(uint32_t stack)
{ return TOS_CALL(fmp_gemdos, GEMDOS_SUPER, TOS_LONG(stack)); }
static inline int32_t tos_fcreate(uint32_t name, int16_t attr)
{ return TOS_CALL(fmp_gemdos, GEMDOS_FCREATE, TOS_LONG(name), (uint16_t)attr); }
static inline int32_t tos_cconws(uint32_t text) { return TOS_CALL(fmp_gemdos, GEMDOS_CCONWS, TOS_LONG(text)); }
static inline int32_t tos_fopen(uint32_t name, int16_t mode)
{ return TOS_CALL(fmp_gemdos, GEMDOS_FOPEN, TOS_LONG(name), (uint16_t)mode); }
static inline int32_t tos_fclose(int16_t handle)
{ return TOS_CALL(fmp_gemdos, GEMDOS_FCLOSE, (uint16_t)handle); }
static inline int32_t tos_fread(int16_t handle, uint32_t count, uint32_t buffer)
{ return TOS_CALL(fmp_gemdos, GEMDOS_FREAD, (uint16_t)handle, TOS_LONG(count), TOS_LONG(buffer)); }
static inline int32_t tos_fwrite(int16_t handle, uint32_t count, uint32_t buffer)
{ return TOS_CALL(fmp_gemdos, GEMDOS_FWRITE, (uint16_t)handle, TOS_LONG(count), TOS_LONG(buffer)); }
static inline int32_t tos_fdelete(uint32_t name)
{ return TOS_CALL(fmp_gemdos, GEMDOS_FDELETE, TOS_LONG(name)); }
static inline int32_t tos_fseek(uint32_t offset, int16_t handle, int16_t mode)
{ return TOS_CALL(fmp_gemdos, GEMDOS_FSEEK, TOS_LONG(offset), (uint16_t)handle, (uint16_t)mode); }

/* the calls the kit declares rather than models (os.h, "DECLARED CALLS"): the trap, the frame as each binding pushes it */
static inline int32_t tos_fattrib(uint32_t name, int16_t wflag, int16_t attrib)
{ return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_FATTRIB, TOS_LONG(name), (uint16_t)wflag, (uint16_t)attrib); }
static inline int32_t tos_fdup(int16_t handle)
{ return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_FDUP, (uint16_t)handle); }
static inline int32_t tos_fforce(int16_t standard, int16_t other)
{ return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_FFORCE, (uint16_t)standard, (uint16_t)other); }
static inline int32_t tos_frename(int16_t zero, uint32_t old_name, uint16_t new_name)
{ return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_FRENAME, (uint16_t)zero, TOS_LONG(old_name), new_name); }
static inline int32_t tos_pexec(int16_t mode, uint32_t name, uint32_t cmdline, uint32_t env)
{ return TOS_DECLARED(TRAP_GEMDOS, fmp_gemdos, GEMDOS_PEXEC, (uint16_t)mode, TOS_LONG(name), TOS_LONG(cmdline), TOS_LONG(env)); }
static inline int32_t tos_initmous(int16_t type, uint32_t param, uint32_t vector)
{ return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_INITMOUS, (uint16_t)type, TOS_LONG(param), TOS_LONG(vector)); }
static inline int32_t tos_floprd(uint32_t buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track,
                                 int16_t side, int16_t count)
{
    return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_FLOPRD, TOS_LONG(buffer), TOS_LONG(filler), (uint16_t)device, (uint16_t)sector,
                        (uint16_t)track, (uint16_t)side, (uint16_t)count);
}

static inline int32_t tos_flopwr(uint32_t buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track,
                                 int16_t side, int16_t count)
{
    return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_FLOPWR, TOS_LONG(buffer), TOS_LONG(filler), (uint16_t)device, (uint16_t)sector,
                        (uint16_t)track, (uint16_t)side, (uint16_t)count);
}
static inline int32_t tos_flopfmt(uint32_t buffer, uint32_t filler, int16_t device, int16_t sectors, int16_t track,
                                  int16_t side, int16_t interleave, uint32_t magic, int16_t virgin)
{
    return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_FLOPFMT, TOS_LONG(buffer), TOS_LONG(filler), (uint16_t)device, (uint16_t)sectors,
                        (uint16_t)track, (uint16_t)side, (uint16_t)interleave, TOS_LONG(magic), (uint16_t)virgin);
}
static inline int32_t tos_xbtimer(int16_t timer, int16_t control, int16_t data, uint32_t vector)
{
    return TOS_DECLARED(TRAP_XBIOS, fmp_xbios, XBIOS_XBTIMER, (uint16_t)timer, (uint16_t)control, (uint16_t)data, TOS_LONG(vector));
}

/* ---- the original's bindings (src/tos.c) ---- */
int32_t xbios_physbase(void);                                                           /* $277C6 */
int32_t bios_setexc(int16_t number, uint32_t vector);                                   /* $278EC */
int32_t xbios_logbase(void);                                                            /* $277DA */
int32_t xbios_getrez(void);                                                             /* $277EE */
int32_t xbios_setscreen(const void *log, const void *phys, int16_t rez);                /* $27802 */
int32_t xbios_setpalette(const void *table);                                            /* $27824 */
int32_t xbios_setcolor(int16_t index, int16_t colour);                                  /* $2783C */
int32_t gemdos_malloc_largest(void);                                                    /* $27858 */
int32_t gemdos_malloc(uint32_t size);                                                   /* $27870 */
/* the release's: a block of `bytes` when `largest` (the largest free block) leaves `reserve` bytes beside it, else 0 */
static inline uint8_t *malloc_leaving(uint32_t reserve, int32_t largest, uint32_t bytes)
{
    if (largest < (int32_t)(bytes + reserve))
        return 0;
    return (uint8_t *)(uintptr_t)tos_malloc(bytes);
}
int32_t gemdos_mfree(const void *block);                                                /* $27888 */
int32_t gemdos_fgetdta(void);                                                           /* $28C74 */
int32_t gemdos_fsfirst(const char *pattern, int16_t attr);                              /* $28C88 */
int32_t gemdos_fsnext(void);                                                            /* $28CA4 */
int32_t gemdos_mshrink(const void *block, uint32_t size);                               /* $278A0 */
int32_t xbios_vsync(void);                                                              /* $278C0 */
int32_t gemdos_super(const void *stack);                                                /* $278D4 */
int32_t xbios_random(void);                                                             /* $27908 */
int32_t gemdos_fdelete(const char *name);                                               /* $2795A */
int32_t gemdos_fseek(uint32_t offset, int16_t handle, int16_t mode);                    /* $27972 */
int32_t gemdos_fcreate(const char *name, int16_t attr);                                 /* $289CA */
int32_t gemdos_fopen(const char *name, int16_t mode);                                   /* $289E6 */
int32_t gemdos_fclose(int16_t handle);                                                  /* $28A02 */
int32_t gemdos_fread(int16_t handle, void *buffer, uint32_t count);                     /* $28A1A */
int32_t gemdos_fwrite(int16_t handle, const void *buffer, uint32_t count);              /* $28A3C */
int32_t gemdos_fcreate_alt(const char *name, int16_t attr);                             /* $28A5E */
int32_t gemdos_fopen_alt(const char *name, int16_t mode);                               /* $28A7A */
int32_t gemdos_fclose_alt(int16_t handle);                                              /* $28A96 */
int32_t gemdos_fread_alt(int16_t handle, uint32_t count, void *buffer);                 /* $28AAE */
int32_t gemdos_fwrite_alt(int16_t handle, uint32_t count, const void *buffer);          /* $28AD0 */
int32_t gemdos_fdelete_alt(const char *name);                                           /* $28AF2 */
#define DOS_MODE_OLDFILE    1005                 /* AmigaDOS Open modes: an existing file, Fopen ... */
#define DOS_MODE_NEWFILE    1006                 /* ... or a new one, Fcreate */
int32_t dos_open(const char *name, int32_t mode);                                       /* $28BA8 */
int32_t xbios_supexec(uint32_t routine);                                                /* $2791C */
int32_t gemdos_fattrib(const char *name, int16_t wflag, int16_t attrib);                /* $27994 */
int32_t gemdos_fdup(int16_t handle);                                                    /* $279B6 */
int32_t gemdos_fforce(int16_t standard, int16_t other);                                 /* $279CE */
int32_t gemdos_frename(int16_t zero, const char *old_name, int16_t new_name);           /* $279EA */
int32_t xbios_initmous(int16_t type, const void *param, uint32_t vector);               /* $277A6 */
int32_t xbios_xbtimer(int16_t timer, int16_t control, int16_t data, uint32_t vector);   /* $27934 */
int32_t xbios_floprd(void *buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track, int16_t side,
                     int16_t count);                                                    /* $28B0A */
int32_t xbios_flopwr(const void *buffer, uint32_t filler, int16_t device, int16_t sector, int16_t track, int16_t side,
                     int16_t count);                                                    /* $28B3C */
int32_t xbios_flopfmt(void *buffer, uint32_t filler, int16_t device, int16_t sectors, int16_t track, int16_t side, int16_t interleave,
                      uint32_t magic, int16_t virgin);                                  /* $28B6E */
int32_t gemdos_trap(uint16_t function, const uint16_t *args);                           /* $27A10 */
int32_t bios_trap(uint16_t function, const uint16_t *args);                             /* $27A38 */
int32_t xbios_trap(uint16_t function, const uint16_t *args);                            /* $27A60 */
#define TOS_EINVFN          (-32)                /* TOS's answer to a function number it does not know */
int32_t dos_close(uint32_t handle);                                                     /* $28C0C */
int32_t dos_read(uint32_t handle, uint32_t count, void *buffer);                        /* $28C28 */
int32_t dos_write(uint32_t handle, uint32_t count, const void *buffer);                 /* $28C4E */

#endif
