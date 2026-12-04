; A program to load into RAM through a monitor, built with
;     cl69 -A -o blocks.s19 -e start blocks.s
; Each .org starts a block, which goes at its address.

ACIA_STATUS = $A000
ACIA_DATA   = $A001

        .export start           ; the entry point (-e start, or -e)

        .org    $1000           ; the program
start:  ldx     #message
        jsr     puts
        swi                     ; back to the monitor
message:
        .byte   "HELLO", 13, 10, 0

        .org    $1100           ; its subroutine
puts:   lda     ,x+
        beq     @done
@wait:  ldb     ACIA_STATUS
        bitb    #$02            ; room to send?
        beq     @wait
        sta     ACIA_DATA
        bra     puts
@done:  rts
