| Inner loops: chunky to planar (304-byte wide chunky buffer -> 8 consecutive planes, 40-byte rows) and tiles
	.cpu 68020
	.text
	.globl	c2p_run,block_same,draw_opaque,draw_partial,compose,first_diff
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

| void c2p_run(u8 *chunky, u8 *planes, u32 n): n blocks of 32x8 pixels side by side
c2p_run:move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	move.l	12(%sp),%d0
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	lea	3*PL(%a1),%a1
	lsl.l	#2,%d0
	move.l	%d0,wid
	moveq	#40,%d1
	sub.l	%d0,%d1
	move.l	%d1,dmod
	lsl.l	#3,%d0
	move.l	#304,%d1
	sub.l	%d0,%d1
	move.l	%d1,smod
	move.w	#8,rows
1:	move.l	%a1,%a6
	add.l	wid(%pc),%a6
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
	add.l	smod(%pc),%a0
	add.l	dmod(%pc),%a1
	subq.w	#1,rows
	bne	1b
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
	.align	2
wid:	.long	0
smod:	.long	0
dmod:	.long	0
rows:	.word	0

| u32 block_same(u8 *a, u8 *b): 32x8 pixels equal?
block_same:
	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	moveq	#7,%d1
1:	cmpm.l	(%a0)+,(%a1)+
	bne.s	2f
	cmpm.l	(%a0)+,(%a1)+
	bne.s	2f
	cmpm.l	(%a0)+,(%a1)+
	bne.s	2f
	cmpm.l	(%a0)+,(%a1)+
	bne.s	2f
	cmpm.l	(%a0)+,(%a1)+
	bne.s	2f
	cmpm.l	(%a0)+,(%a1)+
	bne.s	2f
	cmpm.l	(%a0)+,(%a1)+
	bne.s	2f
	cmpm.l	(%a0)+,(%a1)+
	bne.s	2f
	lea	304-32(%a0),%a0
	lea	304-32(%a1),%a1
	dbra	%d1,1b
	moveq	#1,%d0
	rts
2:	moveq	#0,%d0
	rts

| void draw_opaque(list of {dst,src}, ended by 0)
draw_opaque:
	move.l	4(%sp),%a1
	movem.l	%d2-%d7/%a2-%a3,-(%sp)
	lea	304.w,%a3
	bra.s	2f
1:	move.l	(%a1)+,%a0
	movem.l	(%a0)+,%d0-%d7
	move.l	%d0,(%a2)
	move.l	%d1,4(%a2)
	move.l	%d2,304(%a2)
	move.l	%d3,308(%a2)
	move.l	%d4,608(%a2)
	move.l	%d5,612(%a2)
	move.l	%d6,912(%a2)
	move.l	%d7,916(%a2)
	movem.l	(%a0),%d0-%d7
	move.l	%d0,1216(%a2)
	move.l	%d1,1220(%a2)
	move.l	%d2,1520(%a2)
	move.l	%d3,1524(%a2)
	move.l	%d4,1824(%a2)
	move.l	%d5,1828(%a2)
	move.l	%d6,2128(%a2)
	move.l	%d7,2132(%a2)
2:	move.l	(%a1)+,%d0
	move.l	%d0,%a2
	bne.s	1b
	movem.l	(%sp)+,%d2-%d7/%a2-%a3
	rts

| void draw_partial(list of {dst,src,mask}); transparent source pixels are 0
draw_partial:
	move.l	4(%sp),%a1
	movem.l	%d2-%d5/%a2-%a4,-(%sp)
	lea	nibmask(%pc),%a4
	moveq	#15,%d5
	bra.s	9f
1:	move.l	(%a1)+,%a0
	move.l	(%a1)+,%a3
	moveq	#7,%d4
2:	moveq	#0,%d0
	move.b	(%a3)+,%d0
	beq.s	8f
	move.l	%d0,%d1
	lsr.w	#4,%d0
	beq.s	4f
	cmp.w	%d5,%d0
	beq.s	3f
	move.l	(%a4,%d0.w*4),%d2
	and.l	(%a2),%d2
	or.l	(%a0),%d2
	move.l	%d2,(%a2)
	bra.s	4f
3:	move.l	(%a0),(%a2)
4:	and.w	%d5,%d1
	beq.s	8f
	cmp.w	%d5,%d1
	beq.s	5f
	move.l	(%a4,%d1.w*4),%d2
	and.l	4(%a2),%d2
	or.l	4(%a0),%d2
	move.l	%d2,4(%a2)
	bra	8f
5:	move.l	4(%a0),4(%a2)
8:	addq.l	#8,%a0
	lea	304(%a2),%a2
	dbra	%d4,2b
9:	move.l	(%a1)+,%d0
	move.l	%d0,%a2
	bne.s	1b
	movem.l	(%sp)+,%d2-%d5/%a2-%a4
	rts
	.align	2
nibmask:.long	0xffffffff,0xffffff00,0xffff00ff,0xffff0000,0xff00ffff,0xff00ff00,0xff0000ff,0xff000000
	.long	0x00ffffff,0x00ffff00,0x00ff00ff,0x00ff0000,0x0000ffff,0x0000ff00,0x000000ff,0

| void compose(u32 *dst, u32 *im, u32 rows, u32 dx): put a 32-pixel wide object (mask + 4 planes) on 64-pixel rows of 4 planes
compose:move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	move.l	12(%sp),%d0
	move.l	16(%sp),%d1
	movem.l	%d2-%d7,-(%sp)
	moveq	#32,%d2
	sub.l	%d1,%d2				| left shift for the low half
	subq.w	#1,%d0
1:	move.l	(%a1)+,%d3			| mask
	beq	3f
	move.l	%d3,%d4
	lsr.l	%d1,%d3
	lsl.l	%d2,%d4
	not.l	%d3
	not.l	%d4
	cmp.l	#-1,%d4				| nothing in the second half
	beq	4f
	.rept	4
	move.l	(%a1)+,%d5
	move.l	%d5,%d6
	lsr.l	%d1,%d5
	lsl.l	%d2,%d6
	move.l	(%a0),%d7
	and.l	%d3,%d7
	or.l	%d5,%d7
	move.l	%d7,(%a0)+
	move.l	(%a0),%d7
	and.l	%d4,%d7
	or.l	%d6,%d7
	move.l	%d7,(%a0)+
	.endr
2:	dbra	%d0,1b
	movem.l	(%sp)+,%d2-%d7
	rts
4:	.rept	4
	move.l	(%a1)+,%d5
	lsr.l	%d1,%d5
	move.l	(%a0),%d7
	and.l	%d3,%d7
	or.l	%d5,%d7
	move.l	%d7,(%a0)
	addq.l	#8,%a0
	.endr
	bra.s	2b
3:	lea	16(%a1),%a1
	lea	32(%a0),%a0
	bra.s	2b

| u32 first_diff(u32 *a, u32 *b, u32 n): index of the first different longword, or n
first_diff:
	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	move.l	12(%sp),%d0
	move.w	%d0,%d1
	subq.w	#1,%d1
1:	cmpm.l	(%a0)+,(%a1)+
	dbne	%d1,1b
	beq.s	2f				| ran out: all equal, d0 = n
	sub.w	%d1,%d0
	subq.w	#1,%d0
2:	rts

| void put_cells(u32 *src[4], u8 *dst, u32 rows, u32 plane_bytes): four cells (one byte per plane and row) -> longwords of four interleaved planes
	.globl	put_cells
	.type	put_cells,@function
put_cells:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	movem.l	48(%sp),%a4-%a6
	movem.l	(%a4),%a0-%a3
	move.l	60(%sp),%a4
	move.l	%a6,%d7
	move.l	#0x00ff00ff,%a6
	subq.w	#1,%d7
1:	move.l	(%a0)+,%d0		| A0 A1 A2 A3
	move.l	(%a2)+,%d2
	move.l	%d2,%d4
	swap	%d4
	move.l	%d0,%d5
	move.w	%d4,%d5			| A0 A1 C0 C1
	swap	%d0
	move.w	%d2,%d0			| A2 A3 C2 C3
	move.l	(%a1)+,%d1
	move.l	(%a3)+,%d3
	move.l	%d3,%d4
	swap	%d4
	move.l	%d1,%d6
	move.w	%d4,%d6			| B0 B1 D0 D1
	swap	%d1
	move.w	%d3,%d1			| B2 B3 D2 D3
	move.l	%a6,%d2
	move.l	%d6,%d4
	lsr.l	#8,%d4
	eor.l	%d5,%d4
	and.l	%d2,%d4
	eor.l	%d4,%d5
	move.l	%d5,(%a5)
	add.l	%a4,%a5
	lsl.l	#8,%d4
	eor.l	%d4,%d6
	move.l	%d6,(%a5)
	add.l	%a4,%a5
	move.l	%d1,%d4
	lsr.l	#8,%d4
	eor.l	%d0,%d4
	and.l	%d2,%d4
	eor.l	%d4,%d0
	move.l	%d0,(%a5)
	add.l	%a4,%a5
	lsl.l	#8,%d4
	eor.l	%d4,%d1
	move.l	%d1,(%a5)
	add.l	%a4,%a5
	dbra	%d7,1b
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| u32 tile_conv(u8 *pixels, u32 *pen_table, u32 *out, u8 *mask, u32 row): converts rows row..7 of an 8x8 tile, one byte per
| plane; returns the first row that has a pen without a colour yet, or 8
	.globl	tile_conv
	.type	tile_conv,@function
	.macro	PX2
	add.l	%d1,%d1
	move.b	(%a0)+,%d0
	or.l	(%a1,%d0.l*4),%d1
	add.l	%d1,%d1
	move.b	(%a0)+,%d2
	or.l	(%a1,%d2.l*4),%d1
	.endm
tile_conv:
	movem.l	%d2-%d5/%a2-%a3,-(%sp)
	movem.l	28(%sp),%a0-%a3
	move.l	44(%sp),%d3
	moveq	#0,%d0
	moveq	#0,%d2
	add.l	%d3,%a3
	lea	(%a0,%d3.l*8),%a0
	lea	(%a2,%d3.l*4),%a2
1:	move.b	(%a0)+,%d0
	move.l	(%a1,%d0.l*4),%d1
	add.l	%d1,%d1
	move.b	(%a0)+,%d2
	or.l	(%a1,%d2.l*4),%d1
	PX2
	PX2
	PX2
	move.l	%d1,(%a2)+
	move.l	%d1,%d4
	swap	%d4
	or.l	%d1,%d4
	move.w	%d4,%d5
	lsr.w	#8,%d5
	or.b	%d5,%d4
	not.b	%d4
	and.b	(%a3)+,%d4
	bne.s	2f
	addq.l	#1,%d3
	cmp.w	#8,%d3
	bne.s	1b
2:	move.l	%d3,%d0
	movem.l	(%sp)+,%d2-%d5/%a2-%a3
	rts

| void mark_row(u32 *map, u32 *shadow, u8 *mark, u32 x): 19 longs from x on (rows of 32): mark[k*30]=1 where they differ
	.globl	mark_row
	.type	mark_row,@function
mark_row:
	movem.l	4(%sp),%a0-%a1
	move.l	16(%sp),%d0
	moveq	#31,%d1
	sub.w	%d0,%d1				| longs before the wrap, -1
	lea	(%a0,%d0.l*4),%a0
	lea	(%a1,%d0.l*4),%a1
	move.l	%a2,-(%sp)
	move.l	16(%sp),%a2
	moveq	#18,%d0
1:	cmpm.l	(%a0)+,(%a1)+
	beq.s	2f
	move.b	#1,(%a2)
2:	lea	30(%a2),%a2
	dbra	%d1,3f
	lea	-128(%a0),%a0
	lea	-128(%a1),%a1
3:	dbra	%d0,1b
	move.l	(%sp)+,%a2
	rts

| void scan_rows(u16 *vram, u16 *shadow, u32 my, u32 rows, u32 c, u8 *flags): map rows my.. (of 64 cells), 38 cells from column c: flags[r]=1 where they differ
	.globl	scan_rows
	.type	scan_rows,@function
scan_rows:
	movem.l	%d2-%d7/%a2-%a5,-(%sp)
	movem.l	44(%sp),%a2-%a3
	movem.l	52(%sp),%d6-%d7
	move.l	60(%sp),%d3
	move.l	64(%sp),%a4
	lsl.w	#7,%d6
	moveq	#64,%d5
	sub.w	%d3,%d5
	lsr.w	#1,%d5			| longs before the wrap
	moveq	#19,%d4
	cmp.w	%d4,%d5
	bls.s	1f
	move.w	%d4,%d5
1:	sub.w	%d5,%d4
	add.w	%d4,%d4				| both as places to enter the runs of compares, 4 bytes each
	add.w	%d4,%d4
	neg.w	%d4
	add.w	%d5,%d5
	add.w	%d5,%d5
	neg.w	%d5
	add.w	%d3,%d3			| byte offset of c
	subq.w	#1,%d7
2:	move.w	%d6,%d2
	and.w	#0x0fff,%d2		| the shadow has 32 rows
	move.w	%d6,%d0
	add.w	%d3,%d0
	lea	(%a2,%d0.w),%a0
	move.w	%d2,%d0
	add.w	%d3,%d0
	lea	(%a3,%d0.w),%a1
	jmp	3f(%pc,%d5.w)
	.rept	19
	cmpm.l	(%a0)+,(%a1)+
	bne.s	5f
	.endr
3:	tst.w	%d4
	beq.s	6f
	lea	(%a2,%d6.w),%a0
	lea	(%a3,%d2.w),%a1
	jmp	4f(%pc,%d4.w)
5:	move.b	#1,(%a4)
	bra.s	6f
	.rept	19
	cmpm.l	(%a0)+,(%a1)+
	bne.s	5b
	.endr
4:
6:	addq.l	#1,%a4
	add.w	#128,%d6
	and.w	#0x1fff,%d6
	dbra	%d7,2b
	movem.l	(%sp)+,%d2-%d7/%a2-%a5
	rts

| void fill8(u32 *d, u32 v, u32 n): n times 8 longs
	.globl	fill8
	.type	fill8,@function
fill8:	movem.l	%d2-%d7/%a2-%a3,-(%sp)
	move.l	36(%sp),%a0
	move.l	40(%sp),%d1
	move.l	44(%sp),%d0
	move.l	%d1,%d2
	move.l	%d1,%d3
	move.l	%d1,%d4
	move.l	%d1,%d5
	move.l	%d1,%d6
	move.l	%d1,%d7
	move.l	%d1,%a2
	lsl.l	#5,%d0
	add.l	%d0,%a0
	lsr.l	#5,%d0
	subq.w	#1,%d0
1:	movem.l	%d1-%d7/%a2,-(%a0)
	dbra	%d0,1b
	movem.l	(%sp)+,%d2-%d7/%a2-%a3
	rts

| u32 pick(Pen *p, u32 n, u32 rgb, u32 *sq, u32 k): a new colour, number k: every pen (rgb, distance, error, weight.w, colour.w) that is nearer
| to it takes it; returns the index of the pen with the largest error, which is left in pickerr
	.globl	pick,pickerr
	.type	pick,@function
pick:	movem.l	%d2-%d7/%a2-%a4,-(%sp)
	move.l	40(%sp),%a0
	move.l	44(%sp),%d7
	move.l	52(%sp),%a1
	move.l	56(%sp),%d6
	moveq	#0,%d0			| sq points at the square of 0
	move.b	51(%sp),%d0
	neg.l	%d0
	lea	(%a1,%d0.l*4),%a4		| blue
	moveq	#0,%d0
	move.b	50(%sp),%d0
	neg.l	%d0
	lea	(%a1,%d0.l*4),%a3		| green
	moveq	#0,%d0
	move.b	49(%sp),%d0
	neg.l	%d0
	lea	(%a1,%d0.l*4),%a2		| red
	moveq	#0,%d0
	moveq	#0,%d4			| largest error
	move.w	%d7,%d5			| its place, counted down
	subq.w	#1,%d7
1:	move.b	2(%a0),%d0
	move.l	(%a3,%d0.l*4),%d1
	move.b	1(%a0),%d0
	add.l	%d1,%d1
	add.l	(%a2,%d0.l*4),%d1
	move.b	3(%a0),%d0
	add.l	%d1,%d1
	add.l	(%a4,%d0.l*4),%d1
	move.l	8(%a0),%d2
	cmp.l	4(%a0),%d1
	bcc.s	3f
	move.l	%d1,4(%a0)
	move.w	%d6,14(%a0)
	move.l	#60000,%d2
	cmp.l	%d2,%d1
	bcs.s	2f
	move.l	%d2,%d1
2:	move.w	12(%a0),%d2
	mulu.w	%d1,%d2
	move.l	%d2,8(%a0)
3:	cmp.l	%d4,%d2
	bls.s	4f
	move.l	%d2,%d4
	move.w	%d7,%d5
4:	lea	16(%a0),%a0
	dbra	%d7,1b
	move.l	%d4,pickerr
	moveq	#0,%d0
	move.w	46(%sp),%d0
	subq.w	#1,%d0
	sub.w	%d5,%d0
	movem.l	(%sp)+,%d2-%d7/%a2-%a4
	rts
	.bss
	.align	2
pickerr:.long	0
	.text

| void split8(u32 *src, u32 *d, u32 *e, u32 rows): 8 longs a row -> 4 to each of two hardware sprites
	.globl	split8
	.type	split8,@function
split8:	movem.l	%d2-%d7/%a2-%a3,-(%sp)
	movem.l	36(%sp),%a0-%a2
	move.l	48(%sp),%d0
	subq.w	#1,%d0
1:	movem.l	(%a0)+,%d1-%d7/%a3
	move.l	%d1,(%a1)+
	move.l	%d2,(%a1)+
	move.l	%d3,(%a1)+
	move.l	%d4,(%a1)+
	move.l	%d5,(%a2)+
	move.l	%d6,(%a2)+
	move.l	%d7,(%a2)+
	move.l	%a3,(%a2)+
	dbra	%d0,1b
	movem.l	(%sp)+,%d2-%d7/%a2-%a3
	rts

| u32 hw_strip(u8 *pixels, u32 *pen_table, u8 *out, s32 step, u32 rows, u32 flip): a column 8 pixels wide of an object
| -> mask and four planes, 20 bytes a row. Clear pens have 0 in the table, and those without a colour yet 0x10: with four
| pixels to a register the upper half of each byte is free, and a 1 there tells. Returns the rows left then, or 0
	.globl	hw_strip,compose_or
	.type	hw_strip,@function
	.macro	QUAD a,b,c,d,r
	moveq	#0,\r
	moveq	#1,%d4
	add.l	\a&~3(%a2),%d4			| four clear pixels
	beq.s	3f
	move.b	\a(%a2),%d0
	move.l	(%a1,%d0.l*4),\r
	add.l	\r,\r
	move.b	\b(%a2),%d0
	or.l	(%a1,%d0.l*4),\r
	add.l	\r,\r
	move.b	\c(%a2),%d0
	or.l	(%a1,%d0.l*4),\r
	add.l	\r,\r
	move.b	\d(%a2),%d0
	or.l	(%a1,%d0.l*4),\r
3:
	.endm
	.macro	STRIP flip
1:
	.if	\flip
	QUAD	7,6,5,4,%d1
	QUAD	3,2,1,0,%d2
	.else
	QUAD	0,1,2,3,%d1
	QUAD	4,5,6,7,%d2
	.endif
	move.b	%d1,%d4
	or.b	%d2,%d4
	and.b	%d3,%d4
	bne	9f
	lsl.l	#4,%d1
	or.l	%d2,%d1
	beq.s	7f
	move.l	%d1,%d4
	swap	%d4
	or.l	%d1,%d4
	move.w	%d4,%d5
	lsr.w	#8,%d5
	or.b	%d5,%d4
	move.b	%d4,(%a3)
	move.b	%d1,16(%a3)
	rol.l	#8,%d1
	move.b	%d1,4(%a3)
	rol.l	#8,%d1
	move.b	%d1,8(%a3)
	rol.l	#8,%d1
	move.b	%d1,12(%a3)
	add.l	%a4,%a2
	lea	20(%a3),%a3
	dbra	%d7,1b
	bra	8f
7:	move.b	%d1,(%a3)
	move.b	%d1,4(%a3)
	move.b	%d1,8(%a3)
	move.b	%d1,12(%a3)
	move.b	%d1,16(%a3)
	add.l	%a4,%a2
	lea	20(%a3),%a3
	dbra	%d7,1b
	bra	8f
	.endm
hw_strip:
	movem.l	%d2-%d7/%a2-%a4,-(%sp)
	movem.l	40(%sp),%a2-%a4
	exg	%a3,%a1
	move.l	%a4,%a3
	move.l	52(%sp),%a4
	move.l	56(%sp),%d7
	moveq	#0,%d0
	moveq	#-16,%d3
	subq.w	#1,%d7
	tst.l	60(%sp)
	bne	5f
	STRIP	0
5:	STRIP	1
8:	moveq	#-1,%d7
9:	moveq	#0,%d0
	move.w	%d7,%d0
	addq.w	#1,%d0
	movem.l	(%sp)+,%d2-%d7/%a2-%a4
	rts

| u32 zoom_row(u8 *s, u8 *xs, u8 *t, u8 *d, u8 *m, u32 st, u32 W, u32 cut): a line of a scaled object: pixels s[xs[..]] through
| the pens t to four planes at d and masks at m, st bytes each. Pens from cut on are clear. -> a pen without a colour, or -1
	.globl	zoom_row
	.type	zoom_row,@function
zoom_row:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	movem.l	48(%sp),%a0-%a4
	move.l	68(%sp),%a6
	move.l	72(%sp),%d6
	move.l	76(%sp),%d5
	lea	spread,%a5
	moveq	#0,%d0
	moveq	#0,%d1
	move.l	%a6,%d7
	subq.w	#1,%d7
1:	moveq	#0,%d2
	moveq	#0,%d3
	moveq	#8,%d4
	cmp.w	%d4,%d6
	bcc.s	2f
	move.w	%d6,%d4
	beq.s	5f
2:	subq.w	#1,%d4
3:	move.b	(%a1)+,%d0
	move.b	(%a0,%d0.w),%d1
	add.l	%d2,%d2
	add.b	%d3,%d3
	cmp.b	%d5,%d1
	bcc.s	4f
	move.b	(%a2,%d1.w),%d0
	beq.s	9f
	or.l	(%a5,%d0.w*4),%d2
	addq.b	#1,%d3
4:	dbra	%d4,3b
	subq.w	#8,%d6
	bcc.s	5f
	neg.w	%d6				| pixels missing in the last byte
	lsl.l	%d6,%d2
	lsl.b	%d6,%d3
	moveq	#0,%d6
5:	move.l	%a6,%d0
	add.l	%d0,%d0
	move.b	%d3,(%a4)
	move.b	%d3,(%a4,%a6.l)
	move.b	%d3,(%a4,%a6.l*2)
	add.l	%a6,%d0
	move.b	%d3,(%a4,%d0.l)
	addq.l	#1,%a4
	move.b	%d2,(%a3,%d0.l)
	lsr.l	#8,%d2
	move.b	%d2,(%a3,%a6.l*2)
	lsr.l	#8,%d2
	move.b	%d2,(%a3,%a6.l)
	lsr.l	#8,%d2
	move.b	%d2,(%a3)+
	moveq	#0,%d0
	dbra	%d7,1b
	moveq	#-1,%d1
9:	move.l	%d1,%d0
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| u32 cut_row(u16 *map, u16 *end, u32 n, u32 *q, u8 *shapes, u32 rows, s32 x): add the shapes of n map cells, the first one
| x pixels left of bit 0, to the longs at q; at end the map goes on 64 cells before. -> 0: all of them empty
	.globl	cut_row
	.type	cut_row,@function
cut_row:movem.l	%d2-%d7/%a2-%a6,-(%sp)
	movem.l	48(%sp),%a0-%a1
	move.l	56(%sp),%d6
	movem.l	60(%sp),%a2-%a3
	move.l	68(%sp),%d7
	move.l	72(%sp),%d5
	lea	FB+0x900000,%a4			| CLS
	lsl.w	#3,%d7
	neg.w	%d7				| 8 bytes of code a row
	moveq	#0,%d4
	subq.w	#1,%d6
1:	cmp.l	%a0,%a1
	bne.s	2f
	lea	-128(%a0),%a0
2:	moveq	#0,%d0
	move.w	(%a0)+,%d0
	tst.b	(%a4,%d0.l)
	bne.s	4f
3:	subq.l	#8,%d5
	dbra	%d6,1b
	move.l	%d4,%d0
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
4:	lea	(%a3,%d0.l*8),%a5
	move.l	%a2,%a6
	moveq	#1,%d4
	move.l	%d5,%d3
	bmi.s	6f
	jmp	5f(%pc,%d7.w)
	.rept	8
	moveq	#0,%d0
	move.b	(%a5)+,%d0
	lsl.l	%d3,%d0
	or.l	%d0,(%a6)+
	.endr
5:	bra.s	3b
6:	neg.l	%d3
	jmp	7f(%pc,%d7.w)
	.rept	8
	moveq	#0,%d0
	move.b	(%a5)+,%d0
	lsr.l	%d3,%d0
	or.l	%d0,(%a6)+
	.endr
7:	bra	3b

| void compose_or(u32 *dst, u32 *im, u32 rows, u32 dx, u32 *cut): the same where nothing has been put yet; cut: a long per
| row with the pixels to leave out, or 0
	.type	compose_or,@function
	.macro	PUT cut
1:	.if	\cut
	move.l	(%a2)+,%d7
	not.l	%d7
	move.l	(%a1)+,%d3
	and.l	%d7,%d3
	.else
	move.l	(%a1)+,%d3
	.endif
	beq.s	3f
	lsl.l	%d2,%d3
	beq.s	4f
	.rept	4
	move.l	(%a1)+,%d5
	.if	\cut
	and.l	%d7,%d5
	.endif
	move.l	%d5,%d6
	lsr.l	%d1,%d5
	or.l	%d5,(%a0)+
	lsl.l	%d2,%d6
	or.l	%d6,(%a0)+
	.endr
	dbra	%d0,1b
	bra	9f
4:	.rept	4
	move.l	(%a1)+,%d5
	.if	\cut
	and.l	%d7,%d5
	.endif
	lsr.l	%d1,%d5
	or.l	%d5,(%a0)
	addq.l	#8,%a0
	.endr
	dbra	%d0,1b
	bra	9f
3:	lea	16(%a1),%a1
	lea	32(%a0),%a0
	dbra	%d0,1b
	bra	9f
	.endm
compose_or:
	movem.l	%d2-%d7/%a2,-(%sp)
	movem.l	32(%sp),%a0-%a1
	movem.l	40(%sp),%d0-%d1
	moveq	#32,%d2
	sub.l	%d1,%d2
	subq.w	#1,%d0
	move.l	48(%sp),%a2
	tst.l	48(%sp)
	bne	5f
	PUT	0
5:	PUT	1
9:	movem.l	(%sp)+,%d2-%d7/%a2
	rts
