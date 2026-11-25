; serial.s: characters through the 6850 ACIA.
        .include "board.inc"
        .export serial_init, serial_getc
        .export serial_putc, serial_puts

RDRF    = %00000001     ; status: one has come in
TDRE    = %00000010     ; status: one can be sent

        .code

; Reset the ACIA, then set it to 8N1:
; 8 bits, no parity, 1 stop bit.
serial_init:
        lda     #%00000011      ; master reset
        sta     ACIA_STATUS
        lda     #%00010101      ; 8N1, clock / 16
        sta     ACIA_STATUS
        rts

; Wait for a character, and return it in A.
serial_getc:
        lda     ACIA_STATUS
        bita    #RDRF
        beq     serial_getc
        lda     ACIA_DATA
        rts

; Send the character in A, when the ACIA can take it.
serial_putc:
        pshs    b
@wait:  ldb     ACIA_STATUS
        bitb    #TDRE
        beq     @wait
        sta     ACIA_DATA
        puls    b,pc            ; restore B, return

; Send the string X points at, up to its 0.
serial_puts:
@next:  lda     ,x+
        beq     @done
        bsr     serial_putc
        bra     @next
@done:  rts
