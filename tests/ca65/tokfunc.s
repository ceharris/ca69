; The token functions and the functions on tokens and strings.

; .concat, .string and .sprintf make strings.
        .byte   .concat("ab", "cd", "")
        .byte   .string(name), .string(::sc::nm), .string(3*4-20)
        .byte   .sprintf("%s%03d|%-4d|%+d|%x|%X|%#x|%o|%c", "lab", 7, 42, 5, 255, 171, 15, 8, 65)
        .byte   .sprintf("%.2s|%%|%5d|%.3d|%05d", "abcd", 12, 7, -42)
        .byte   .strlen(.sprintf("%s%03d", "label", 7))

; .ident makes a name.
        .ident("zz") = 5
        .ident(.concat("y", "y")) = 6
        .byte   zz, yy
lbl:    .byte   .ident(.sprintf("%s", "lbl")) - lbl

; .left, .mid and .right take tokens, in braces if they include commas.
        .byte   .left(2, {1, 2, 3}) 3, .right(1, 4 5 6), .mid(1, 1, 7 8 9)
        .byte   .left(-1, 1) 9, .mid(200, 1, 1 2 3)
        .byte   .left(1, .mid(1, 2, 1 2 3)) + 0, .left(1, .left(2, 4 5 6))

; .tcount, .match and .xmatch look at tokens.
        .byte   .tcount(), .tcount(b c d), .tcount({}), .tcount({1, 2})
        .byte   .match(1 2, 3 4), .match(foo, "s"), .xmatch(1 2, 1 2), .xmatch(1 2, 1 3)
        .byte   .match(.and, &&), .xmatch(.def, .defined), .match(.byte, .res)
        .byte   .match({b, c}, {d, e}), .match(, ), .match({}, {}), .xmatch(foo, Foo)
        .byte   .strat("hello", 1), .ismnemonic(foo)

; In macros, defines and repeats they run where the body is used.
        .macro  m arg
        .byte   .tcount(arg), .left(1, arg)
        .endmacro
        m       {7 8 9}
        .define D .right(1, 4 5)
        .byte   D, .string(D)
        .repeat 3, i
        .byte   .strat(.sprintf("%d", i * 3), 0)
        .endrepeat

; Not in a branch that isn't assembled, but in an .elseif's condition.
        .if 0
        .byte   .concat(1)
        .elseif .xmatch(.left(1, foo bar), foo)
        .byte   2
        .endif
