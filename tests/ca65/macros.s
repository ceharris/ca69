; Conditional assembly and macros.
        .macro  pair a1, a2
        .byte   a1
        .ifblank a2
        .byte   $ff
        .else
        .byte   a2
        .endif
        .endmacro

        .macro  count p1, p2, p3
        .byte   .paramcount
        .endmacro

        .macro  loop n
        .local  top
top:    .dbyt   top
        .if     n = 0
        .exitmacro
        .endif
        .byte   n
        .endmacro

        pair    1, 2
        pair    3
        count
        count   1
        count   1, , 3
        loop    0
        loop    5
        .byte   .blank(), .blank(x1)

flag    =       1
        .if     flag
        .byte   $11
        .elseif flag = 2
        .byte   $22
        .else
        .byte   $33
        .endif
        .ifdef  flag
        .byte   $44
        .endif
        .ifndef flag
        .byte   $55
        .endif
        .ifconst flag
        .byte   $66
        .endif
        .assert flag = 1, error, "flag"
