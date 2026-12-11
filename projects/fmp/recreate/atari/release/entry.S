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
