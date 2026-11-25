; The board's 6850 ACIA, at $A000.
        .export acia_init, acia_puts

status  = $A000                  ; read: status; write: control
data    = $A001

        .segment "DPVARS": direct
count:  .res    1                ; characters written

        .code
acia_init:
        lda     #$03             ; master reset
        sta     status
        lda     #$15             ; 8 bits, no parity, 1 stop bit, /16
        sta     status
        clr     count
        rts

acia_puts:                       ; X points at a string, ending in 0
@next:  lda     ,x+
        beq     @done
@wait:  ldb     status
        bitb    #$02             ; transmit data register empty?
        beq     @wait
        sta     data
        inc     count
        bra     @next
@done:  rts
