| desktop_check.py's parent for FULL.PRG: what a desktop does -- a program started, waited for, and started again --
| with a place to look at the machine before and after each run. Position-independent: the check wraps its bytes in a
| GEMDOS header (launcher_base its one fixup). It shrinks its memory, waits for a key (the check arms its breakpoints meanwhile), then RUNS times:
| the largest free block to d7, launcher_before, Pexec "FULL.PRG" from the current folder (its answer to d6), the
| largest free block to d5, launcher_after, a key; then the end.
	.equ	RUNS, 2
	.equ	TPA_BYTES, 0x1000
	.text
	.globl	launcher_start, launcher_before, launcher_after
launcher_start:
	move.l	4(%sp),%a3			| the basepage
	lea	TPA_BYTES(%a3),%sp
	move.l	#TPA_BYTES,-(%sp)
	move.l	%a3,-(%sp)
	clr.w	-(%sp)
	move.w	#0x4a,-(%sp)			| Mshrink
	trap	#1
	lea	12(%sp),%sp
	bsr.s	key
	moveq	#RUNS-1,%d4
run:	bsr.s	largest
	move.l	%d0,%d7
launcher_before:
	nop
	clr.l	-(%sp)				| the parent's environment
	pea	nothing(%pc)
	pea	name(%pc)
	clr.w	-(%sp)				| load and go
	move.w	#0x4b,-(%sp)			| Pexec
	trap	#1
	lea	16(%sp),%sp
	move.l	%d0,%d6
	bsr.s	largest
	move.l	%d0,%d5
launcher_after:
	nop
	bsr.s	key
	dbf	%d4,run
	clr.w	-(%sp)				| Pterm0
	trap	#1
largest:
	moveq	#-1,%d0
	move.l	%d0,-(%sp)
	move.w	#0x48,-(%sp)			| Malloc(-1)
	trap	#1
	addq.l	#6,%sp
	rts
key:	move.w	#7,-(%sp)			| Crawcin
	trap	#1
	addq.l	#2,%sp
	rts
name:	.asciz	"FULL.PRG"
nothing:
	.byte	0
	.even
	.globl	launcher_base
launcher_base:					| the program's one fixup: its address once loaded, which tells the
	.long	0				| loaded copy from one in a disk buffer
