; Rolling Thunder 2 loader (AmigaDOS executable). Finds an 8 MB block of fast RAM anywhere (Zorro II or a 32-bit card),
; loads the data there, corrects the addresses in it (reloc.bin), stops the OS and starts the engine.
; The files are made for a block at $200000. LOW: its first part is only filled by the engine, once the OS is gone, so it
; may still be in use now; only the rest has to be free.
; It can be started from a Shell in the directory of the files, or by a double click on its icon.
	machine	68020
_LVOForbid=-132
_LVOGetMsg=-372
_LVOReplyMsg=-378
_LVOWaitPort=-384
_LVOCurrentDir=-126
_LVOPermit=-138
_LVOSupervisor=-30
_LVOAllocAbs=-204
_LVOFreeMem=-210
_LVOCacheClearU=-636
_LVOOpenLibrary=-552
_LVOCloseLibrary=-414
_LVOOpen=-30
_LVOClose=-36
_LVORead=-42
_LVOOutput=-60
_LVOWrite=-48
_LVOLoadView=-222
_LVOWaitTOF=-270
MemList=322
LOW=$140000
SIZE=$6c0000
BLOCK=$800000
RELOC=$7ec000				; where the list goes, past the end of low.bin
	section	code,code
start:	move.l	4.w,a6
	move.l	276(a6),a2			; ThisTask
	tst.l	172(a2)				; pr_CLI: 0 if the Workbench started it; then a message comes
	bne.s	.cli
	lea	92(a2),a2			; pr_MsgPort
	move.l	a2,a0
	jsr	_LVOWaitPort(a6)
	move.l	a2,a0
	jsr	_LVOGetMsg(a6)
	lea	wbmsg(pc),a0
	move.l	d0,(a0)
.cli:
	lea	dosname(pc),a1
	moveq	#36,d0
	jsr	_LVOOpenLibrary(a6)
	move.l	d0,a5
	tst.l	d0
	beq	exit
	move.l	wbmsg(pc),d0
	beq.s	.gfx
	move.l	d0,a0
	move.l	36(a0),a0			; sm_ArgList: the icon, and where it is
	move.l	(a0),d1
	exg	a5,a6
	jsr	_LVOCurrentDir(a6)
	lea	olddir(pc),a0
	move.l	d0,(a0)
	lea	conname(pc),a0			; there is no output: a window that stays until it is closed, if something is written
	move.l	a0,d1
	move.l	#1006,d2
	jsr	_LVOOpen(a6)
	lea	out(pc),a0
	move.l	d0,(a0)
	exg	a5,a6
.gfx:	lea	gfxname(pc),a1
	moveq	#39,d0
	jsr	_LVOOpenLibrary(a6)
	move.l	d0,a4
	lea	msg_os(pc),a3
	tst.l	d0
	beq	fail
; every fast memory region, best first: blocks on 64 KB limits from its end down
	jsr	_LVOForbid(a6)
	move.l	MemList(a6),a2
.region:tst.l	(a2)
	beq.s	.none
	btst	#2,15(a2)			; mh_Attributes: MEMF_FAST
	beq.s	.nextr
	move.l	20(a2),d2			; mh_Lower
	clr.w	d2				; the list header takes the first bytes
	move.l	24(a2),d3			; mh_Upper
	addq.l	#7,d3
	sub.l	#BLOCK,d3
	bcs.s	.nextr
	clr.w	d3
.try:	cmp.l	d2,d3
	bcs.s	.nextr
	move.l	d3,a1
	add.l	#LOW,a1
	move.l	#SIZE,d0
	jsr	_LVOAllocAbs(a6)
	tst.l	d0
	bne.s	.found
	sub.l	#$10000,d3
	bcc.s	.try
.nextr:	move.l	(a2),a2
	bra.s	.region
.none:	jsr	_LVOPermit(a6)
	lea	msg_mem(pc),a3
	bra	fail
.found:	jsr	_LVOPermit(a6)
	move.l	d3,d4				; d4: the block
	lea	msg_load(pc),a3
	bsr	print
	lea	files(pc),a2
.next:	move.l	(a2)+,d3			; offset in the block
	beq.s	.fix
	add.l	d4,d3
	move.l	(a2)+,d7			; size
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
.err:	move.l	d4,a1
	add.l	#LOW,a1
	move.l	#SIZE,d0
	jsr	_LVOFreeMem(a6)
	lea	msg_file(pc),a3
	bra	fail
; add the distance to every address in the list
.fix:	move.l	d4,d1
	sub.l	#$200000,d1
	move.l	d4,a0
	add.l	#RELOC,a0
.rel:	move.l	(a0)+,d0
	beq.s	.go
	move.l	d4,a1
	add.l	d0,a1
	add.l	d1,(a1)
	bra.s	.rel
.go:	exg	a4,a6
	sub.l	a1,a1
	jsr	_LVOLoadView(a6)
	jsr	_LVOWaitTOF(a6)
	jsr	_LVOWaitTOF(a6)
	exg	a4,a6
	jsr	_LVOForbid(a6)
	jsr	_LVOCacheClearU(a6)
	move.l	d4,a3
	add.l	#$710000,a3			; the engine
	lea	super(pc),a5
	jsr	_LVOSupervisor(a6)
super:	move.w	#$2700,sr
	jmp	(a3)
fail:	bsr	print
	move.l	wbmsg(pc),d0
	beq.s	.lib
	exg	a5,a6
	move.l	out(pc),d1
	beq.s	.dir
	jsr	_LVOClose(a6)
.dir:	move.l	olddir(pc),d1
	jsr	_LVOCurrentDir(a6)
	exg	a5,a6
.lib:	move.l	a5,a1
	jsr	_LVOCloseLibrary(a6)
exit:	move.l	wbmsg(pc),d2
	beq.s	.cli
	jsr	_LVOForbid(a6)			; so that the code is not taken away before the end
	move.l	d2,a1
	jsr	_LVOReplyMsg(a6)
.cli:	moveq	#20,d0
	rts
print:	exg	a5,a6
	move.l	wbmsg(pc),d0
	beq.s	.cli
	move.l	out(pc),d0
	bne.s	.to
	exg	a5,a6
	rts
.cli:	jsr	_LVOOutput(a6)
.to:	move.l	d0,d1
	move.l	a3,d2
	moveq	#0,d3
.l:	tst.b	(a3,d3.l)
	beq.s	.w
	addq.l	#1,d3
	bra.s	.l
.w:	jsr	_LVOWrite(a6)
	exg	a5,a6
	rts
files:	dc.l	$140000,$c0000
	dc.b	"sound1.bin",0
	even
	dc.l	$262000,$4e000
	dc.b	"sound2.bin",0
	even
	dc.l	$22a000,$16000
	dc.b	"sound3.bin",0
	even
	dc.l	$2f2000,$e000
	dc.b	"sound4.bin",0
	even
	dc.l	$300000,$410000
	dc.b	"assets.bin",0
	even
	dc.l	$710000,$10000
	dc.b	"engine.bin",0
	even
	dc.l	$720000,$d0000
	dc.b	"low.bin",0
	even
	dc.l	RELOC,$8000
	dc.b	"reloc.bin",0
	even
	dc.l	0
wbmsg:	dc.l	0
olddir:	dc.l	0
out:	dc.l	0
conname:dc.b	"CON:20/40/600/70/Rolling Thunder 2/AUTO/CLOSE/WAIT",0
dosname:dc.b	"dos.library",0
gfxname:dc.b	"graphics.library",0
msg_load:dc.b	"Rolling Thunder 2 - loading...",10,0
msg_mem:dc.b	"Needs 8 MB of fast RAM in one piece, 6.75 MB of it free.",10,"Boot without extra programs and try again.",10,0
msg_os:	dc.b	"Needs AGA and Kickstart 3.0 or later.",10,0
msg_file:dc.b	"Cannot read the game data files.",10,0
	END
