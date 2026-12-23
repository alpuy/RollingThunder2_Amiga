; Rolling Thunder 2 loader (AmigaDOS executable). Loads the data at its fixed addresses, stops the OS, starts the engine.
; Needs 2 MB chip + 8 MB fast RAM at $200000-$9FFFFF.
	machine	68020
_LVOForbid=-132
_LVOSupervisor=-30
_LVOAllocAbs=-204
_LVOFreeMem=-210
_LVOOpenLibrary=-552
_LVOCloseLibrary=-414
_LVOOpen=-30
_LVOClose=-36
_LVORead=-42
_LVOOutput=-60
_LVOWrite=-48
_LVOLoadView=-222
_LVOWaitTOF=-270
BASE=$340000
SIZE=$6c0000
	section	code,code
start:	move.l	4.w,a6
	lea	dosname(pc),a1
	moveq	#36,d0
	jsr	_LVOOpenLibrary(a6)
	move.l	d0,a5
	tst.l	d0
	beq	exit
	lea	gfxname(pc),a1
	moveq	#39,d0
	jsr	_LVOOpenLibrary(a6)
	move.l	d0,a4
	lea	msg_mem(pc),a3
	move.l	#SIZE,d0
	lea	BASE,a1
	jsr	_LVOAllocAbs(a6)
	tst.l	d0
	beq	fail
	lea	msg_load(pc),a3
	bsr	print
	lea	files(pc),a2
.next:	move.l	(a2)+,d3		; address
	beq.s	.go
	move.l	(a2)+,d7		; size
	move.l	a2,d1
.skip:	tst.b	(a2)+
	bne.s	.skip
	move.l	a2,d0
	addq.l	#1,d0
	bclr	#0,d0
	move.l	d0,a2
	move.l	#1005,d2
	exg	a5,a6
	jsr	_LVOOpen(a6)
	move.l	d0,d6
	beq.s	.bad
	move.l	d0,d1
	move.l	d3,d2
	move.l	d7,d3
	jsr	_LVORead(a6)
	move.l	d0,d5
	move.l	d6,d1
	jsr	_LVOClose(a6)
	exg	a5,a6
	tst.l	d5
	bgt.s	.next
	bra.s	.err
.bad:	exg	a5,a6
.err:	lea	BASE,a1
	move.l	#SIZE,d0
	jsr	_LVOFreeMem(a6)
	lea	msg_file(pc),a3
	bra	fail
.go:	exg	a4,a6
	sub.l	a1,a1
	jsr	_LVOLoadView(a6)
	jsr	_LVOWaitTOF(a6)
	jsr	_LVOWaitTOF(a6)
	exg	a4,a6
	jsr	_LVOForbid(a6)
	lea	super(pc),a5
	jsr	_LVOSupervisor(a6)
super:	move.w	#$2700,sr
	jmp	$910000
fail:	bsr	print
	move.l	a5,a1
	jsr	_LVOCloseLibrary(a6)
exit:	moveq	#20,d0
	rts
print:	exg	a5,a6
	jsr	_LVOOutput(a6)
	move.l	d0,d1
	move.l	a3,d2
	moveq	#0,d3
.l:	tst.b	(a3,d3.l)
	beq.s	.w
	addq.l	#1,d3
	bra.s	.l
.w:	jsr	_LVOWrite(a6)
	exg	a5,a6
	rts
files:	dc.l	$340000,$c0000
	dc.b	"sound1.bin",0
	even
	dc.l	$462000,$4e000
	dc.b	"sound2.bin",0
	even
	dc.l	$42a000,$16000
	dc.b	"sound3.bin",0
	even
	dc.l	$4f2000,$e000
	dc.b	"sound4.bin",0
	even
	dc.l	$500000,$410000
	dc.b	"assets.bin",0
	even
	dc.l	$910000,$10000
	dc.b	"engine.bin",0
	even
	dc.l	$920000,$d0000
	dc.b	"low.bin",0
	even
	dc.l	0
dosname:dc.b	"dos.library",0
gfxname:dc.b	"graphics.library",0
msg_load:dc.b	"Rolling Thunder 2 - loading...",10,0
msg_mem:dc.b	"Needs 8 MB of fast RAM free at $200000-$9FFFFF.",10,"Boot without extra programs and try again.",10,0
msg_file:dc.b	"Cannot read the game data files.",10,0
	END
