; Assembled by the ca69_include test (--dump-code, with -I for other/).
        .include "inc/defs.inc"         ; relative to this file
        lda     #VALUE
        .incbin "inc/bytes.bin"         ; 01 02 03 04
        .incbin "inc/bytes.bin", 1, 2   ; 02 03
        .incbin "inc/bytes.bin", 3      ; 04
        .include "inc/nested.inc"
        nop
