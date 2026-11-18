; Segment shortcuts (.code, .rodata, .data, .bss), and .pushseg/.popseg.
        .byte   1
        .rodata
        .byte   2
        .data
        .byte   3
        .bss
        .res    2
        .code
        .byte   4
        .pushseg
        .data
        .byte   5
        .pushseg
        .rodata
        .byte   6
        .popseg
        .byte   7                       ; DATA
        .popseg
        .byte   8                       ; CODE
        .segment "DATA"
        .pushseg
        .code
        .byte   9
        .popseg
        .byte   10                      ; DATA
