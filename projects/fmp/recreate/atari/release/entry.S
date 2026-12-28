| The release program's own code beside the C (atari/release/release.py): its first instruction -- GEMDOS starts a
| program at its TEXT's first byte, with the basepage at 4(%sp) -- a jump to the start stub (splice.py's _start_stub),
| and the Timer A vector's handler between two sounds, which the original keeps as a bare rte at timer_a_idle_irq
| ($24B00): the C hands it out through FMP_ENTRY (include/addrs.h, sound.h's TIMER_A_IDLE_IRQ).
	.section .text.entry,"ax",@progbits
	jmp	(fmp_splice_program_start).l

	.text
	.globl	fmp_splice_timer_a_idle_irq
	.even
fmp_splice_timer_a_idle_irq:
	rte

| etv_critic while the game runs (src/desktop.c): TOS calls it with a disk's BIOS error at 4(%sp) and takes d0 for
| the call's answer. The error itself: the GEMDOS call fails and the game says so, where the desktop's handler would
| put its alert over the game's screen, waiting for a pointer the game has taken.
	.globl	fmp_critical_error
	.even
fmp_critical_error:
	move.w	4(%sp),%d0
	ext.l	%d0
	rts
