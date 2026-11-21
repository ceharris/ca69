; Segments at an offset in their area and at a fixed run address
; (offset.cfg).
.import __INIT_LOAD__

.segment "CODE"
        .byte $c1
        .dbyt dlab, ilab, vlab, __INIT_LOAD__

.segment "DATA"
dlab:   .byte $d1, $d2

.segment "INIT"
ilab:   .byte $a1, $a2

.segment "VEC"
vlab:   .byte $f1, $f2, $f3, $f4
