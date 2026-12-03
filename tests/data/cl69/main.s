; Calls sub/lib.s's foo.
        .import foo
        .include "defs.inc"
        .segment "CODE"
        jsr     foo
        .byte   WIDTH
