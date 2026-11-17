; The listing test (listing.lst): ca65's layout, with 4-digit addresses.
	.import ext
	.export start
start:	lda #1		; a comment
	ldx ext		; filled in by the linker
loop:	bra loop
	lda off,x	; sized once off is known
	.include "listing.inc"
.macro twice v
	nop
	lda #v
.endmacro
	twice 5
.if 0
	nop
.endif
	.res 6
	.res 2, $ff
	.byte 1,2,3,4,5,6,7,8,9,10,11,12,13,14
	.listbytes 5
	.byte 1,2,3,4,5,6
	.listbytes unlimited
	.byte 1,2,3,4,5,6,7,8,9,10,11,12,13,14
	.list off
	nop		; not listed
	.list on

	.segment "DATA"
msg:	.byte "hi", 0
	.segment "CODE"
	.org $c000
abs:	nop
	.reloc
off = 5
	rts
