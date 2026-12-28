| tight.py's AUTO program: takes the machine's free memory but for hog_room bytes, then runs \GAME\FULL.PRG in what is left,
| the current folder still the root as TOS leaves it for AUTO. Without that much memory, or when it cannot take the rest, it
| ends and the game never starts. Position-independent, no fixup.
	.equ	MALLOC, 0x48
	.equ	MSHRINK, 0x4a
	.equ	PEXEC, 0x4b
	.equ	TPA_BYTES, 0x1000
	.text
start:
	move.l	4(%sp),%a3			| the basepage
	lea	TPA_BYTES(%a3),%sp
	move.l	#TPA_BYTES,-(%sp)
	move.l	%a3,-(%sp)
	clr.w	-(%sp)
	move.w	#MSHRINK,-(%sp)
	trap	#1
	moveq	#-1,%d0
	bsr.s	malloc				| the largest free block
	sub.l	hog_room(%pc),%d0
	bls.s	end
	bsr.s	malloc				| its bottom: the room left lies above
	tst.l	%d0
	beq.s	end
	clr.l	-(%sp)				| the parent's environment
	pea	nothing(%pc)
	pea	name(%pc)
	clr.w	-(%sp)				| load and go
	move.w	#PEXEC,-(%sp)
	trap	#1
end:	clr.w	-(%sp)				| Pterm0
	trap	#1
malloc:	move.l	%d0,-(%sp)
	move.w	#MALLOC,-(%sp)
	trap	#1
	addq.l	#6,%sp
	rts
	.even
hog_room:
	.long	0
name:	.asciz	"\\GAME\\FULL.PRG"
nothing:
	.byte	0
	.even
