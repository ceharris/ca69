; The debug file (ld69 --dbgfile; README.md): this module assembled
; with -g, ext.s with -g in a library, putc.s without -g.
        .export start
        .import ext, putc, unused, __DATA_LOAD__
konst   = 5
minus   = -2
viaimp  = putc + 1
dataload = __DATA_LOAD__
noval   = unused
count   .set 1
count   .set count + 1
        .macro  twice
        nop
        nop
        .endmacro
        .struct point
xc      .byte
yc      .byte
        .endstruct
        .enum   color
        red
        green
        .endenum
        .segment "CODE"
start:  lda     #konst
        twice
        .repeat 2
        incb
        .endrepeat
        jsr     putc
        .word   __DATA_LOAD__
        .proc   pr
inner:  jsr     ext
@c:     jmp     @c
        .endproc
        .scope
anon:   nop
        .endscope
        .include "inc.s"
        .segment "DATA"
tab:    .byte   count, .lobyte(minus)
        .incbin "blob.bin"
        .segment "BSS"
buf:    .res    4
        .segment "VECTORS"
        .word   start
