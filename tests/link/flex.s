; ld69's FLEX binaries (format = flex, flex.cfg) against ASMB's: this is
; flex.asm in ca69's syntax, and flex.cmd the binary ASMB makes from
; that source. A run of more than 255 bytes, a gap, a second memory
; area, and a transfer address (-e start).
        .export start
        .segment "CODE"
start:  ldx #table
        lda #3
loop:   sta ,x+
        deca
        bne loop
        jmp $CD03
        .res 4
table:  .word $1234
        .repeat 100
        .word *
        .endrepeat
        .segment "MSG"
        .byte "HELLO", 4
