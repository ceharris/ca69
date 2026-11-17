		.include "acia.h.s"
		.include "cc.h.s"

ACIA_PORT	= $80F0
ACIA_CTRL 	= ACIA_PORT
ACIA_DATA 	= ACIA_PORT+1
ACIA_TDRE	= %00000010
ACIA_DIV16	= %00000001
ACIA_RESET	= %00000011
ACIA_8N1	= %00010100
ACIA_RIE	= %10000000

ACIA_NOT_RTS	= %01000000

ACIA_CONFIG	= ACIA_DIV16|ACIA_8N1|ACIA_RIE

ACIA_HIGH_WATER	= 240
ACIA_LOW_WATER 	= 8


		.segment "ZEROPAGE": direct
acia_head:
		.res 2
acia_tail:
		.res 2

		.segment "ACIA"
acia_ring:
		.res 256


		.segment "CODE"

;-----------------------------------------------------------------------
; acia_init:
; Initialize the ACIA hardware and ring buffer.
;
		.export acia_init
acia_init:
		; zero the ring buffer head and tail pointers
		ldx #0
		stx <acia_head
		stx <acia_tail
		;
		; reset the ACIA
		lda #ACIA_RESET
		sta ACIA_CTRL
		;
		; configure the ACIA
		lda #ACIA_CONFIG
		sta ACIA_CTRL
		rts


;-----------------------------------------------------------------------
; acia_putc:
; Transmits a character via the ACIA.
;
; On entry:
;	A = character to transmit
;
		.export acia_putc
acia_putc:
		pshs a
@await_tdre:
		lda ACIA_CTRL
		anda #ACIA_TDRE
		beq @await_tdre
		puls a
		sta ACIA_DATA
		rts
		

;-----------------------------------------------------------------------
; acia_getc:
; Reads next character from the ACIA ring buffer if one is waiting.
;
; On return:
;	carry set => A = next character received from ACIA
;	carry clear => no character is waiting
;
		.export acia_getc
acia_getc:
		pshs b
		orcc #FLAG_F		; disable FIRQ
		ldd <acia_head		; D = head pointer
		cmpd <acia_tail		; compare tail pointer
		bne @char_waiting	; if not same, a character is waiting
		andcc #~(FLAG_C|FLAG_F)	; clear carry, enable FIRQ
		puls b
		rts
@char_waiting:
		pshs x			; preserve registers
		tfr d,x			; B = LSB of head pointer
		lda acia_ring,x		; A = character at head of ring
		incb			; next head position
		stb <acia_head+1	; store LSB of head pointer
		;
		; check whether we should reassert RTS
		ldb <acia_tail+1	; B = LSB of tail pointer
		subb <acia_head+1	; B = tail - head
		cmpb #ACIA_LOW_WATER	; low water mark reached?
		bne @no_rts_change	; nope
		;
		; assert RTS signal to resume input
		ldb #ACIA_CONFIG&~ACIA_NOT_RTS
		stb ACIA_CTRL
@no_rts_change:
		puls x			; restore registers
		puls b
		orcc #FLAG_C		; set carry
		andcc #~FLAG_F		; enable FIRQ
		rts


;-----------------------------------------------------------------------
; acia_waits:
; Reads next character received from the ACIA, waiting if necessary.
;
; On return:
;	A = received character
;
		.export acia_waitc
acia_waitc:
		bsr acia_getc		; read character if available
		bcc acia_waitc		; loop if none available
		rts


;-----------------------------------------------------------------------
; acia_isr:
; Handles an interrupt request from the ACIA. This implementation
; assumes that it is using the 6809 fast interrupt mechanism.
;
		.export acia_isr
acia_isr:
		pshs a,b,x		; preserve registers
@next_char:
		lda ACIA_CTRL		; read ACIA status
		rora			; put RDRF flag into carry
		bcs @read_char		; if carry, a character is waiting
		puls a,b,x		; restore registers
		rti
@read_char:
		lda ACIA_DATA		; read the waiting character
		ldx <acia_tail		; get the tail pointer
		sta acia_ring,x		; put character into ring at tail
		tfr x,d			; B = tail pointer LSB
		incb			; next ring buffer position
		stb <acia_tail+1	; save new tail pointer LSB
		subb <acia_head+1	; B = tail - head = current length
		cmpb #ACIA_HIGH_WATER	; high water mark reached?
		bne @next_char		; nope
		;
		; deassert RTS signal so we can catch up
		ldb #ACIA_CONFIG|ACIA_NOT_RTS
		stb ACIA_CTRL
		bra @next_char


