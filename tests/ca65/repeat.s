; .repeat: counters, nesting, a count of 0, and repeats in macros.
        .repeat 3, i
        .byte   i
        .endrepeat

        .repeat 2, i
        .repeat 3, j
        .byte   i * 16 + j
        .endrep
        .endrep

        .repeat 0
        .byte   $ff
        .endrepeat

; Only identifiers are replaced, not text in strings.
        .repeat 2, nm
        .byte   .strlen("nm"), nm
        .endrepeat

; A count from a symbol, and a counter used in a label's name.
count   = 4
        .repeat count, k
        .byte   k * k
        .endrepeat

; Repeats in a macro's body, with its parameter as the count.
        .macro  fill n, v
        .repeat n
        .byte   v
        .endrepeat
        .endmacro
        fill    3, $aa
        fill    0, $bb

; Conditionals in each pass.
        .repeat 4, k
        .if     k .mod 2 = 0
        .byte   $e0 + k
        .else
        .byte   $f0 + k
        .endif
        .endrepeat

; Labels made in each pass.
        .repeat 2, k
        .scope
here:   .dbyt   here
        .endscope
        .endrepeat
