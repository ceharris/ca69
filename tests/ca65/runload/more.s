; A piece of DATA aligned to 4, after main's 5 bytes: the padding before
; it, and that of its own .align, have DATA's fillval.
.export dlab3, dlab4, blab2

.segment "DATA"
        .align 4
dlab3:  .byte $d3
        .align 4
dlab4:  .byte $d4

.segment "BSS"
blab2:  .res 2
