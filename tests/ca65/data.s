; Data directives. ca65's .word, .addr and .dword are little-endian and
; ca69's big-endian, so values wider than a byte are written with .dbyt,
; which is big-endian in both.
        .byte   1, $02, %11, 'A', "bc", 255
        .byt    .lobyte($1234), .hibyte($1234), .bankbyte($123456)
        .dbyt   $1234, start, *, $ffff
        .dbyt   .hiword($12345678), .loword($12345678)
        .lobytes $1234, start, end
        .hibytes $1234, start, end
        .asciiz "hi", "", "there"
start:  .byte   * - start, * - start    ; '*' is each value's own address
        .dbyt   * - start, * - start
        .res    3
        .res    2, $ea
        .align  8
        .align  4, $55
        .byte   end - start
end:
