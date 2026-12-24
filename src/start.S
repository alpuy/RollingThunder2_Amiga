| Rolling Thunder 2 A1200 engine: entry point, interrupts, bridges into the original 68000 code
	.cpu 68020
	.equ CUSTOM,0xdff000
	.equ MSTACK,0x10fe00
#define SROM FB+0x240000
#define SSTACK FB+0x26fff0
#define LOWTMP FB+0x920000
	.section .start,"ax"
	.globl _start
_start:	move.w	#0x2700,%sr
	lea	FB+0x9ff000,%sp			| boot stack: BSS (and estack) get cleared below
	lea	CUSTOM,%a5
	move.w	#0x7fff,0x9a(%a5)
	move.w	#0x7fff,0x9c(%a5)
	move.w	#0x7fff,0x96(%a5)
	move.b	#0x7f,0xbfed01
	move.b	#0x7f,0xbfdd00
	moveq	#0,%d0
	movec	%d0,%cacr
	| place the game's own data at the addresses the arcade code expects
	lea	LOWTMP,%a0
	lea	FB+0x200000,%a1
	move.l	#0x40000,%d0
	bsr	copy
	lea	FB+0x300000,%a1
	move.l	#0x40000,%d0
	bsr	copy
	lea	SROM,%a1
	move.l	#0x20000,%d0
	bsr	copy
	suba.l	%a1,%a1
	move.l	#0x24100,%d0
	bsr	copy
	lea	0x100000,%a0
	move.l	#0x10000,%d0
	bsr	clear
	lea	FB+0x260000,%a0
	move.l	#0x10000,%d0
	bsr	clear
	lea	FB+0x400000,%a0
	move.l	#0x2a000,%d0		| not the sound data at FB+0x42a000, FB+0x462000 and FB+0x4f2000
	bsr	clear
	lea	FB+0x440000,%a0
	move.l	#0x21000,%d0
	bsr	clear
	lea	FB+0x4b0000,%a0
	move.l	#0x42000,%d0
	bsr	clear
	lea	__bss,%a0
	move.l	#__ebss,%d0
	sub.l	%a0,%d0
	bsr	clear
	lea	settings,%a0
	lea	0x10ff80,%a1
	moveq	#0x60,%d0
	bsr	copy
	| vectors
	lea	vectors,%a0
	move.w	#255,%d0
	move.l	#crash,%d1
1:	move.l	%d1,(%a0)+
	dbra	%d0,1b
	lea	vectors,%a0
	move.l	#int2,0x68(%a0)
	move.l	#int3,0x6c(%a0)
	move.l	#int4,0x70(%a0)
	move.l	#int6,0x78(%a0)
	movec	%a0,%vbr
	bsr	cache_on
	lea	estack,%sp
	jsr	engine_init
	move.w	#0x2000,%sr
	lea	MSTACK,%sp
	jmp	0x4120

copy:	lsr.l	#2,%d0
1:	move.l	(%a0)+,(%a1)+
	subq.l	#1,%d0
	bne.s	1b
	rts
clear:	lsr.l	#2,%d0
	moveq	#0,%d1
1:	move.l	%d1,(%a0)+
	subq.l	#1,%d0
	bne.s	1b
	rts
cache_on:
	move.l	#0x3111,%d0		| 68030: caches + bursts; 68020 ignores the extra bits
	movec	%d0,%cacr
	movec	%cacr,%d0
	btst	#8,%d0
	bne.s	1f
	move.l	#0x80008000,%d0		| 68040/060 style; harmless high bits elsewhere
	movec	%d0,%cacr
1:	rts

| ---- hooks patched into the game ----
	.text
	.globl	hook_boot,hook_frame,hook_slave,hook_roz,hook_sndcmd,hook_pal
| run C on the engine stack, keeping every game register
	.macro	CCALL f
	movem.l	%d0-%d7/%a0-%a6,-(%sp)
	move.l	%sp,mastersp
	lea	estack,%sp
	jsr	\f
	move.l	mastersp,%sp
	movem.l	(%sp)+,%d0-%d7/%a0-%a6
	.endm
hook_boot:
	CCALL	engine_boot
	tst.w	FB+0x409002
	rts
hook_slave:
	CCALL	slave_main
	tst.w	FB+0x409002
	rts
| Loops of the game that took a fifth of the time of a 14 MHz 68020, with the same results.
| Copy a picture made of blocks of 4x4 cells to the map of the rotation plane (master 4812): %a0 = its header, %d0 = offset
hook_roz:
	movem.l	%d1-%d7/%a1-%a6,-(%sp)
	lea	FB+0x4d0000,%a1
	moveq	#0,%d1
	move.w	(%a0)+,%d1
	adda.l	%d1,%a1
	ext.l	%d0
	adda.l	%d0,%a1
	lea	FB+0x23f880,%a2
	adda.w	(%a0)+,%a2
	lea	FB+0x239ae0,%a3
	movem.w	(%a0)+,%d3-%d6			| x, y, width, height
	move.l	%a0,-(%sp)
	lea	FB+0x9f6000,%a0			| roz_blank: a picture over another one does not change what the plane covers
	move.w	(%a1),%d0
	and.w	#0x1fff,%d0
	tst.b	(%a0,%d0.w)
	bne.s	1f
	move.l	%d6,%d0
	subq.w	#1,%d0
	lsl.l	#8,%d0
	add.l	%d5,%d0
	move.w	-2(%a1,%d0.l*2),%d0
	and.w	#0x1fff,%d0
	tst.b	(%a0,%d0.w)
	beq.s	2f
1:	st	roz_dirty
2:	move.w	%d4,%d1
	and.w	#0x1c,%d1
	lsl.w	#2,%d1
	lea	(%a2,%d1.w),%a4			| row of blocks
	move.w	%d4,%d1
	and.w	#3,%d1
	lea	(%a3,%d1.w*8),%a5		| row in them
	move.l	%a1,%a6
	move.w	%d3,%d0
	move.w	%d5,%d7
3:	move.w	%d0,%d1
	and.w	#0x1c,%d1
	lsr.w	#1,%d1
	moveq	#0,%d2
	move.w	(%a4,%d1.w),%d2
	lsl.l	#5,%d2
	lea	(%a5,%d2.l),%a0
	moveq	#3,%d1
	and.w	%d0,%d1
	bne.s	4f
	cmp.w	#4,%d7
	bcs.s	4f
	move.l	(%a0)+,(%a6)+
	move.l	(%a0)+,(%a6)+
	addq.w	#4,%d0
	subq.w	#4,%d7
	bne.s	3b
	bra.s	6f
4:	move.w	(%a0,%d1.w*2),(%a6)+
	addq.w	#1,%d0
	subq.w	#1,%d7
	beq.s	6f
	addq.w	#1,%d1
	cmp.w	#4,%d1
	bne.s	4b
	bra.s	3b
6:	lea	0x200(%a1),%a1
	addq.w	#1,%d4
	subq.w	#1,%d6
	bne.s	2b
	move.l	(%sp)+,%a0
	movem.l	(%sp)+,%d1-%d7/%a1-%a6
	rts
| Run the 128 objects (master 4ac2); most are empty. The stack is as in the original.
hook_objects:
	lea	0x1001b2,%a6
	move.w	#0x80,-(%sp)
	move.w	#0x80,%d1
1:	cmp.w	#8,%d1
	bcs.s	2f
	move.w	(%a6),%d0
	or.w	138(%a6),%d0
	or.w	276(%a6),%d0
	or.w	414(%a6),%d0
	or.w	552(%a6),%d0
	or.w	690(%a6),%d0
	or.w	828(%a6),%d0
	or.w	966(%a6),%d0
	bne.s	2f
	lea	1104(%a6),%a6
	subq.w	#8,%d1
	bne.s	1b
	bra.s	9f
2:	move.w	(%a6),%d0
	bne.s	3f
	lea	138(%a6),%a6
	subq.w	#1,%d1
	bne.s	2b
	bra.s	9f
3:	move.w	%d1,(%sp)
	move.w	6(%a6),%d1
	and.w	#0x80,%d1
	bne.s	5f
	subq.w	#1,%d0
	lsl.w	#2,%d0
	lea	0x6fa.w,%a0
	movea.l	(%a0,%d0.w),%a0
	jsr	(%a0)
	move.w	4(%a6),%d0
	and.w	#0x40,%d0
	beq.s	5f
	move.w	6(%a6),%d0
	and.w	#3,%d0
	beq.s	4f
	jsr	0x6022.w
4:	jsr	0x4a5c.w
5:	lea	138(%a6),%a6
	move.w	(%sp),%d1
	subq.w	#1,%d1
	bne.s	1b
9:	addq.l	#2,%sp
	rts
| Next used one of the 576 sprite places (slave e5c): (%sp) = places left
hook_sprites:
	tst.l	(%a0)				| used places usually come together
	beq.s	7f
	addq.l	#4,%a0
	jmp	SROM+0xe68
7:	move.w	(%sp),%d6
1:	cmp.w	#8,%d6
	bcs.s	2f
	move.l	(%a0),%d0
	or.l	12(%a0),%d0
	or.l	24(%a0),%d0
	or.l	36(%a0),%d0
	or.l	48(%a0),%d0
	or.l	60(%a0),%d0
	or.l	72(%a0),%d0
	or.l	84(%a0),%d0
	bne.s	2f
	lea	96(%a0),%a0
	subq.w	#8,%d6
	bne.s	1b
	bra.s	9f
2:	tst.l	(%a0)
	bne.s	3f
	lea	12(%a0),%a0
	subq.w	#1,%d6
	bne.s	2b
9:	jmp	SROM+0xeb4
3:	move.w	%d6,(%sp)
	addq.l	#4,%a0
	jmp	SROM+0xe68
| palette upload of one 256-pen bank: %a0 = colours after fading, %a1 = destination, 2(%a6) = colours before fading
hook_pal:
	st	pal_dirty
	movem.l	%d1/%a2,-(%sp)
	move.l	%a1,%d0
	lsr.l	#8,%d0
	lsr.l	#1,%d0
	move.l	%d0,%d1
	and.w	#7,%d0
	lsr.w	#2,%d1
	and.w	#0x18,%d1
	or.w	%d1,%d0
	lea	pal_target,%a2
	move.l	2(%a6),(%a2,%d0.w*4)
	movem.l	(%sp)+,%d1/%a2
	moveq	#2,%d7
	jmp	SROM+0x6d4
hook_sndcmd:
	neg.w	%d1
	movea.w	%d1,%a2
	movea.w	(SROM+0x1212,%a2.l),%a2
	jmp	(SROM+0x1206,%a2.l)
hook_frame:
	CCALL	engine_frame
	jmp	0x4260

| void call_isr(void *handler, void *stack): enter an original interrupt handler, return through its rte
	.globl	call_isr,call_sub
call_isr:
	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	%sp,callsp
	move.l	%a1,%sp
	clr.w	-(%sp)
	pea	1f
	move.w	%sr,-(%sp)
	jmp	(%a0)
1:	move.l	callsp,%sp
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
call_sub:
	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	%sp,callsp
	move.l	%a1,%sp
	jsr	(%a0)
	move.l	callsp,%sp
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| ---- Amiga interrupts ----
#define BLITQ FB+0x9cc000
int3:	movem.l	%d0-%d1/%a0-%a1,-(%sp)
	btst	#6,0xdff01f
	beq.s	3f
	lea	CUSTOM,%a1			| a blit ended: start the next one of the queue
	move.w	#0x0040,0x9c(%a1)
	btst	#6,2(%a1)
	btst	#6,2(%a1)
	bne.s	2f				| not that one
	moveq	#0,%d0
	move.w	blq_tail,%d0
	cmp.w	blq_head,%d0
	beq.s	1f
	lea	BLITQ,%a0
	add.l	%d0,%a0
	move.l	(%a0)+,0x40(%a1)
	move.l	(%a0)+,0x60(%a1)
	move.l	(%a0)+,0x64(%a1)
	move.l	(%a0)+,0x48(%a1)
	move.l	(%a0)+,0x4c(%a1)
	move.l	(%a0)+,0x50(%a1)
	move.l	(%a0)+,0x54(%a1)
	add.w	#32,%d0
	and.w	#0x1fff,%d0
	move.w	%d0,blq_tail
	move.w	2(%a0),0x46(%a1)
	move.w	(%a0),0x58(%a1)
	bra.s	2f
1:	clr.b	blq_on
2:	movem.l	(%sp)+,%d0-%d1/%a0-%a1
	rte
3:
	jsr	vblank_int
	movem.l	(%sp)+,%d0-%d1/%a0-%a1
	rte
int2:	movem.l	%d0-%d1/%a0-%a1,-(%sp)
	jsr	ports_int
	movem.l	(%sp)+,%d0-%d1/%a0-%a1
	rte
int4:	movem.l	%d0-%d1/%a0-%a1,-(%sp)
	jsr	audio_int
	movem.l	(%sp)+,%d0-%d1/%a0-%a1
	rte
int6:	tst.b	0xbfdd00			| 60 times per second: a step of the game is due
	move.w	#0x2000,0xdff09c
	addq.l	#1,ticks
	move.w	#0x8010,0xdff09c		| the rest (sound) at level 3
	rte
	.globl	crash
crash:	move.w	#0x2700,%sr
	movem.l	%d0-%d7/%a0-%a7,crashregs
	move.l	2(%sp),crashpc
1:	move.w	#0x0c00,0xdff106
	move.w	#0xf00,0xdff180
	move.w	#0x00f,0xdff180
	bra.s	1b
settings:
	.incbin	"settings.bin"
	.bss
	.globl	crashregs,crashpc,roz_dirty,mastersp
	.align	2
mastersp:.long	0
callsp:	.long	0
crashregs:.space 64
crashpc:.long	0
roz_dirty:.byte 0
	.align	4
vectors:.space	1024
	.space	4096
estack:
