; Blocks (ca69 -A): each .org starts a block, placed at its address.
; The blocks are out of order, and one only reserves space.

        .include "blocks.inc"

        .org $1100              ; the subroutines, after the program
putc:   sta     ACIA_DATA
        rts
puts:   lda     ,x+
        beq     @done
        bsr     putc
        bra     puts
@done:  rts

        .org $1000              ; the program
start:  ldx     #message
        jsr     puts
        swi
        .align  16, $FF         ; padded with $FF
message:
        .byte   "HELLO", 10, 0
        .align  4               ; reserved: the gap is the area's fill
count:  .word   message, *

        .org $1080              ; space only: filled in a raw image
buffer: .res    32

        .org $1200
table:  .word   putc, puts
        .res    8               ; trailing space isn't written
