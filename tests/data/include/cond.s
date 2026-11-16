; Assembled by the ca69_conditionals test (-D DEBUG=1 -D LEVEL).
        .include "inc/guarded.inc"
        .include "inc/guarded.inc"
        .if DEBUG
        .out "debug build"
        nop
        .endif
        .ifdef LEVEL
        .byte LEVEL
        .endif
