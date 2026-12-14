; vector.c hot loops in 68000 asm (plain 68000: muls.w/mulu.w only, word-aligned accesses).
; The C versions in vector.c stay the reference: the host test (make vttest) runs them.

	section	code,code

; WORD vtDotsA(__reg("a0") const struct VtLoop *p, __reg("d0") WORD nd)
; the vtProject per-dot loop; struct VtLoop layout must match vector.c:
;  0 dcol  4 drow  8 sx  12 sy  16 rec (= &rec[VT_NEAR])  20 ZC  24 YS
; 28 zoe (zo + VT_EYE)  30 cxb (cxp - bx0)  32 bxw (bx1 - bx0)  34 bx0
; 36 cyb (ytop + hh - by0)  38 byh (by1 - by0)  40 by0
; X1[c] = ZC[c] - 5120 bytes, ZS[c] = ZC[c] - 2560, YC[r] = YS[r] - 512 (VtMem order, checked in vector.c)
	xdef	_vtDotsA
	cnop	0,4
_vtDotsA:
	movem.l	d2-d7/a2-a6,-(sp)
	sub.w	#12,sp
	move.l	30(a0),(sp)		; (sp) cxb, 2 bxw
	move.l	34(a0),4(sp)		; 4 bx0, 6 cyb
	move.l	38(a0),8(sp)		; 8 byh, 10 by0
	move.w	d0,d7
	moveq	#0,d6			; n
	move.l	#2048,d5		; half of the >> 12
	move.w	28(a0),d4		; zoe
	move.l	20(a0),d3		; ZC
	move.l	24(a0),d2		; YS
	move.l	16(a0),a6		; rec from VT_NEAR
	move.l	12(a0),a3		; sy
	move.l	8(a0),a2		; sx
	move.l	4(a0),a1		; drow
	move.l	(a0),a0			; dcol
	subq.w	#1,d7
	bmi.s	.done
.loop:
	move.w	(a0)+,d0
	add.w	d0,d0
	move.l	d3,a4
	add.w	d0,a4			; &ZC[c]
	move.w	(a1)+,d1
	add.w	d1,d1
	move.l	d2,a5
	add.w	d1,a5			; &YS[r]
	move.w	#-1,(a2)		; sx[i] = -1 unless it lands in the box
	move.w	(a5),d0
	add.w	(a4),d0
	add.w	d4,d0			; dd
	sub.w	#64,d0			; VT_NEAR
	cmp.w	#2048-64,d0		; VT_RECN - VT_NEAR
	bcc.s	.next			; dd < VT_NEAR or dd >= VT_RECN
	add.w	d0,d0
	move.w	0(a6,d0.w),d0		; k = rec[dd]
	move.w	-512(a5),d1		; YC[r]
	sub.w	-2560(a4),d1		; - ZS[c]
	muls.w	d0,d1
	add.l	d5,d1			; to nearest (vector.c VT_R12)
	lsl.l	#4,d1
	swap	d1			; (WORD)((p + 2048) >> 12)
	add.w	6(sp),d1
	cmp.w	8(sp),d1
	bhi.s	.next			; y < by0 or y > by1 (unsigned)
	add.w	10(sp),d1		; y
	muls.w	-5120(a4),d0		; X1[c] * k
	add.l	d5,d0
	lsl.l	#4,d0
	swap	d0
	add.w	(sp),d0
	cmp.w	2(sp),d0
	bhi.s	.next
	add.w	4(sp),d0		; x
	move.w	d0,(a2)
	move.w	d1,(a3)
	addq.w	#1,d6
.next:
	addq.l	#2,a2
	addq.l	#2,a3
	dbf	d7,.loop
.done:
	move.w	d6,d0
	add.w	#12,sp
	movem.l	(sp)+,d2-d7/a2-a6
	rts

; WORD vtPlotA(__reg("a0") const WORD *px, __reg("a1") const WORD *py, __reg("a2") UWORD *off,
;              __reg("a3") UBYTE *buf, __reg("a4") const UBYTE *lnk, __reg("d0") WORD n, __reg("d1") UWORD bpr,
;              __reg("d2") WORD room)
; the vtRun per-dot plot, vector.c vtPlot: for px >= 0, o = (UWORD)(py * bpr + (px >> 3)), buf[o] |= 0x80 >> (px & 7),
; off[np++] = o; a dot with lnk bit 7 set whose predecessor was drawn sets the same bit on the rows between the two;
; a dot with lnk bits 0..6 = g whose dot i - g is drawn sets its own screen row's pixels between the two x
; (at most room filled pixels a call); returns np
	xdef	_vtPlotA
	cnop	0,4
_vtPlotA:
	movem.l	d2-d7/a2/a4-a6,-(sp)
	move.l	a2,-(sp)		; off, for np
	move.w	d2,a5			; room
	move.l	#$ffff,d5
	moveq	#-1,d7			; y of the dot before, -1 not drawn
	subq.w	#1,d0
	bmi.w	.pdone
.ploop:
	move.w	(a1)+,d4		; y
	move.w	(a0)+,d2
	bmi.w	.pnone			; not drawn this step
	move.w	d4,d3
	mulu.w	d1,d3
	move.w	d2,d6
	lsr.w	#3,d2
	add.w	d2,d3			; o, low word as the C's UWORD
	and.l	d5,d3
	move.w	d3,(a2)+
	not.b	d6			; bit 7 - (px & 7): bset on memory takes the bit number mod 8
	bset	d6,0(a3,d3.l)
	tst.b	(a4)
	bpl.s	.pleft			; no ink on the page line above
	move.w	d7,d2
	bmi.s	.pleft			; it was not drawn
	move.w	d1,d7			; step to the next row towards it
	sub.w	d4,d2
	bpl.s	.pdown
	neg.w	d2
	neg.w	d7
.pdown:
	subq.w	#1,d2			; rows between the two
	ble.s	.pleft
	cmp.w	a5,d2
	ble.s	.pfit
	move.w	a5,d2
	ble.s	.pleft			; no room left
.pfit:
	sub.w	d2,a5
	subq.w	#1,d2
.pfill:
	add.w	d7,d3
	move.w	d3,(a2)+
	bset	d6,0(a3,d3.l)
	dbf	d2,.pfill
.pleft:
	moveq	#$7f,d2
	and.b	(a4)+,d2		; dots back to this page line's ink one column left, 0 none
	beq.s	.pkeep
	add.w	d2,d2
	neg.w	d2
	move.w	-2(a0,d2.w),d2		; its x
	bmi.s	.pkeep			; not drawn
	move.w	-2(a0),d6		; this dot's x
	cmp.w	d6,d2
	ble.s	.plo
	exg	d2,d6			; d2 the lower x, d6 the higher
.plo:
	sub.w	d2,d6
	subq.w	#1,d6			; pixels between the two
	ble.s	.pkeep
	cmp.w	a5,d6
	ble.s	.hfit
	move.w	a5,d6
	ble.s	.pkeep			; no room left
.hfit:
	sub.w	d6,a5
	subq.w	#1,d6
	move.w	d4,d3
	mulu.w	d1,d3			; the row's offset (low word, as the C's UWORD)
.hfill:
	addq.w	#1,d2			; x
	move.w	d2,d7
	lsr.w	#3,d7
	add.w	d3,d7
	move.w	d7,(a2)+
	and.l	d5,d7
	lea	0(a3,d7.l),a6
	move.w	d2,d7
	not.b	d7
	bset	d7,(a6)
	dbf	d6,.hfill
.pkeep:
	move.w	d4,d7
	dbf	d0,.ploop
	bra.s	.pdone
.pnone:
	addq.l	#1,a4
	moveq	#-1,d7
	dbf	d0,.ploop
.pdone:
	move.l	a2,d0
	sub.l	(sp)+,d0
	lsr.l	#1,d0			; np
	movem.l	(sp)+,d2-d7/a2/a4-a6
	rts

; VERTB interrupt server below graphics 39 (supertype.c vbi): a1 = is_Data = &stVB.
; Returns with Z set (d0 = 0) so the rest of the server chain runs.
	xdef	_vbInt
	cnop	0,4
_vbInt:
	addq.l	#1,(a1)
	moveq	#0,d0
	rts
