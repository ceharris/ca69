; The map file test: see map-a.s.
        .export ext, unused_exp
        .import start
        .segment "CODE"
ext:    jsr start
loc2:   rts
unused_exp = $1234
        .segment "DATA"
        .align 4                ; 2 bytes of padding before this piece
d:      .byte 1
        .segment "BSS"
buf:    .res 16
