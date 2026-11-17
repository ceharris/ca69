; Segments, and the symbols the configuration defines.
        .import __DATA_LOAD__, __DATA_SIZE__, __BSS_LOAD__, __BSS_SIZE__

        .segment "CODE"
c1:     .dbyt   d1, r1, b1
        .segment "RODATA"
r1:     .byte   "ro"
        .segment "DATA"
d1:     .dbyt   c1, __DATA_LOAD__, __DATA_SIZE__
        .segment "BSS"
b1:     .res    4
b2:     .res    2
        .segment "CODE"
c2:     .dbyt   c2, b2, __BSS_LOAD__, __BSS_SIZE__
        .segment "DATA"
d2:     .byte   d2 - d1
