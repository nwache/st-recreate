| The spliced C's TOS calls (include/tos.h, FMP_TARGET): int32_t fmp_gemdos/fmp_xbios/fmp_bios(const uint16_t *frame,
| uint32_t words) push the call's word frame so frame[0], the function number, ends lowest, trap, and put the
| stack back. TOS keeps only d3-d7/a3-a6 and GCC expects d2/a2 to survive a call too, so d2/a2 are saved;
| d3, which TOS keeps, holds the stack pointer to come back to.

    .macro TOS_ENTRY name, vector
    .globl  \name
    .even
\name:
    movem.l %d2-%d3/%a2,-(%sp)
    move.l  %sp,%d3
    move.l  16(%sp),%a0             | frame
    move.l  20(%sp),%d1             | words
    adda.l  %d1,%a0
    adda.l  %d1,%a0                 | past the frame's last word
    subq.w  #1,%d1
1:  move.w  -(%a0),-(%sp)
    dbf     %d1,1b
    trap    #\vector
    move.l  %d3,%sp
    movem.l (%sp)+,%d2-%d3/%a2
    rts
    .endm

    .text
    TOS_ENTRY fmp_gemdos, 1
    TOS_ENTRY fmp_xbios, 14
    TOS_ENTRY fmp_bios, 13
