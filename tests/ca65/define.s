; .define: replacements with and without parameters.
        .define ONE 1
        .define LIST 1, 2, 3
        .define TWICE(v) (v * 2)
        .define SUM(p, q) p + q
        .define BYTES(v) .byte v
        .define EMPTY

        .byte   ONE, LIST
; A call's arguments aren't in parentheses: they run to a comma or the
; end of the line, and one in braces ends at the brace.
        .byte   TWICE 3, TWICE(3)+1, TWICE {3}+1
        .byte   SUM 1, 2
        .byte   SUM(1, 2) * 3
        BYTES   {4, 5}
        .byte   6 EMPTY

; Replacement works on tokens, anywhere.
        .define EQU =
value   EQU     7
        .byte   value
        .define LBL here
LBL:    .dbyt   LBL
        .define IFX .if 1
        IFX
        .byte   8
        .endif

; A body keeps the replacement as it was when it was stored.
        .macro  m
        .byte   ONE
        .endmacro
        .undefine ONE
        .define ONE 9
        m
        .byte   ONE
        .define USES 1 + TWICE 5
        .byte   USES

; Names are case-sensitive.
        .define one $10
        .byte   ONE, one

; .definedmacro is for .macro names; .delmacro deletes one.
        .byte   .definedmacro(m), .definedmacro(nope)
        .delmacro m
        .byte   .definedmacro(m)

; In a .repeat, with its counter as an argument.
        .repeat 3, k
        .byte   TWICE k
        .endrepeat
