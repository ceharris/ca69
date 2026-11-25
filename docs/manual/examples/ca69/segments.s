; A module with code, constant data, variables and a direct segment.
        .export start

        .segment "ZPVARS": direct
count:  .res    1               ; reached with direct addressing

        .bss
buffer: .res    64              ; space, with no bytes in the image

        .rodata
banner: .byte   "Ready", 0

        .code
start:  lda     #8
        sta     count
        ldx     #banner
        ldy     #buffer
@copy:  lda     ,x+
        sta     ,y+
        bne     @copy
        rts
