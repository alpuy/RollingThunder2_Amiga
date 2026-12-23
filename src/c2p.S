| void c2p(u8 *chunky, u8 *planes): 288x224 from a 304-byte wide buffer to 8 consecutive planes (40-byte rows)
	.cpu 68020
	.text
	.globl	c2p
	.equ	PL,8960
	.macro	MERGE a,b,s			| swap (b>>s) and a under d7
	move.l	\b,%d6
	lsr.l	#\s,%d6
	eor.l	\a,%d6
	and.l	%d7,%d6
	eor.l	%d6,\a
	lsl.l	#\s,%d6
	eor.l	%d6,\b
	.endm
	.macro	HALF o				| -> d0,d2,d1,d3 = columns o, o+1, o+4, o+5
	move.w	\o(%a0),%d0
	swap	%d0
	move.w	16+\o(%a0),%d0
	move.w	4+\o(%a0),%d1
	swap	%d1
	move.w	20+\o(%a0),%d1
	move.w	8+\o(%a0),%d2
	swap	%d2
	move.w	24+\o(%a0),%d2
	move.w	12+\o(%a0),%d3
	swap	%d3
	move.w	28+\o(%a0),%d3
	move.l	#0x00ff00ff,%d7
	| big-endian merge: a keeps high part, takes high part of b into its low part
	MERGE	%d0,%d2,8
	MERGE	%d1,%d3,8
	move.l	#0x0f0f0f0f,%d7
	MERGE	%d0,%d1,4
	MERGE	%d2,%d3,4
	.endm
c2p:	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	lea	3*PL(%a1),%a1
	lea	224*40(%a1),%a6
	move.l	%a6,endp
1:	lea	36(%a1),%a6
2:	HALF	0
	move.l	%d0,%a2
	move.l	%d2,%a3
	move.l	%d1,%a4
	move.l	%d3,%a5
	HALF	2
	move.l	%a2,%d4				| columns 0,1 with 2,3
	move.l	%a3,%d5
	move.l	#0x33333333,%d7
	MERGE	%d4,%d0,2
	MERGE	%d5,%d2,2
	move.l	#0x55555555,%d7
	MERGE	%d4,%d5,1
	MERGE	%d0,%d2,1
	move.l	%d4,4*PL(%a1)			| plane 7
	move.l	%d5,3*PL(%a1)			| 6
	move.l	%d0,2*PL(%a1)			| 5
	move.l	%d2,1*PL(%a1)			| 4
	move.l	%a4,%d4				| columns 4,5 with 6,7
	move.l	%a5,%d5
	move.l	#0x33333333,%d7
	MERGE	%d4,%d1,2
	MERGE	%d5,%d3,2
	move.l	#0x55555555,%d7
	MERGE	%d4,%d5,1
	MERGE	%d1,%d3,1
	move.l	%d4,(%a1)			| 3
	move.l	%d5,-1*PL(%a1)			| 2
	move.l	%d1,-2*PL(%a1)			| 1
	move.l	%d3,-3*PL(%a1)			| 0
	lea	32(%a0),%a0
	addq.l	#4,%a1
	cmpa.l	%a6,%a1
	bne	2b
	lea	16(%a0),%a0
	addq.l	#4,%a1
	cmpa.l	endp,%a1
	bne	1b
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
	.bss
	.align	2
endp:	.long	0
