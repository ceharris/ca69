; Reserved space and alignment. Linked with reserve.cfg into reserve.bin:
; uninitialized bytes are the area's fillval, the image ends at its last
; initialized byte, and BSS takes no space in it.
        .import __BSS_LOAD__, __BSS_SIZE__

        .segment "CODE"
start:  ldx     #__BSS_LOAD__
        ldd     #__BSS_SIZE__
        jsr     clear           ; forward, in the same segment
        bra     start
        .align  8, $12          ; padding with nop
clear:  clr     ,x+
        subd    #1
        bne     clear
        rts

        .segment "DATA"         ; 4-aligned, so placed on a multiple of 4
        .res    3               ; uninitialized: fillval
table:  .word   start, clear, count
        .align  4               ; uninitialized padding
flag:   .byte   1
        .res    8               ; after the last initialized byte: not written

        .segment "BSS"
buffer: .res    64
count:  .res    2
