; Motorola's data directives, and a wait loop, as macros.
        .macro  fcb     v1, v2, v3, v4
        .byte   v1
        .ifnblank v2
        .byte   v2
        .endif
        .ifnblank v3
        .byte   v3
        .endif
        .ifnblank v4
        .byte   v4
        .endif
        .endmacro

        .macro  wait    count
        .local  again
        ldb     #count
again:  decb
        bne     again
        .endmacro

        fcb     1, 2
        fcb     $10
        wait    5
        wait    10              ; another 'again', of its own

squares:
        .repeat 8, i
        .byte   i * i
        .endrepeat
