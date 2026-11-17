; Numbers, operators and their precedence, and the expression functions.
        .byte   10, $1f, %1010, 'z', '"', 0
        .byte   7 + 3, 7 - 3, 7 * 3, 7 / 3, 7 .mod 3, (-7 / 2) & $ff
        .byte   $f0 & $3c, $f0 | $0f, $ff ^ $0f, ~$0f & $ff
        .byte   $f0 .bitand $3c, $f0 .bitor $0f, $ff .bitxor $0f, .bitnot $0f & $ff
        .byte   1 << 4, $80 >> 3, 1 .shl 5, $40 .shr 2
        .byte   1 = 1, 1 = 2, 1 <> 2, 1 < 2, 2 < 1, 1 <= 1, 2 >= 3, 3 > 2
        .byte   1 && 0, 1 || 0, !0, !5, 1 .and 2, 0 .or 0, 1 .xor 1, .not 0
        .byte   2 + 3 * 4, (2 + 3) * 4, 1 + 2 << 3, 1 | 2 & 3, -2 * -3
        .byte   1 + 1 = 2, 1 < 2 && 3 < 2, 1 || 0 && 0, -(-3)
        .dbyt   -1 & $ffff, 3 * $1000 + 4, $10000 - 1
        .dbyt   .hiword($7fffffff + 1), .hiword(-1 >> 1), .hiword(1 << 31)
        .byte   .lobyte($1234), .hibyte($1234), .bankbyte($123456)
        .dbyt   .loword($12345678), .hiword($12345678)
        .byte   .min(3, 1), .max(3, 1), .min(-1, 0) & $ff, .max(-1, 0)
        .byte   .strlen("hello"), .strlen("")
        .byte   .defined(sym), .defined(nosuch), .def(sym)
        .byte   .const(sym), .const(here)
sym     =       $42
here:   .dbyt   sym, here
