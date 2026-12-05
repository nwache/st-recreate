/* Build-time switches of the Full Metal Planète reconstruction. Each defaults to the ORIGINAL
 * behaviour; override one with -D on the compiler command line (e.g. -DFMP_SKIP_COPY_PROTECTION=1). */
#ifndef FMP_CONFIG_H
#define FMP_CONFIG_H

/* 0 (default): copy_protection_check() runs the original floppy check, so a copy of the disk fails
 *              it and game_main's reaction (apply_copy_protection_result) takes effect.
 * 1:           copy_protection_check() reports a pass without touching the drive. */
#ifndef FMP_SKIP_COPY_PROTECTION
#define FMP_SKIP_COPY_PROTECTION 0
#endif

#endif
