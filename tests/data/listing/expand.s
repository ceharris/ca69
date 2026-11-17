; Macro expansions in the listing (expand.lst, expand-lines.lst).
.macro inner
	nop
.endmacro
.macro outer n
	inner
	lda #n
.if n > 2
	.exitmacro
.endif
	clra
.endmacro
.macro quiet
	nop
	.list off
	clra
.endmacro
	outer 3
	outer 1
	quiet
	nop		; not listed
	.list on
	nop
