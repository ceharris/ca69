; DATA loads in ROM and runs in RAM (runload.cfg): the symbols for its
; load and run addresses, and labels in it, have the addresses each
; should have.
.import __DATA_LOAD__, __DATA_RUN__, __DATA_SIZE__
.import __BSS_LOAD__, __BSS_RUN__, __BSS_SIZE__
.import dlab3, dlab4, blab2

.segment "CODE"
start:  .byte $c1, $c2, $c3
        .dbyt __DATA_LOAD__, __DATA_RUN__, __DATA_SIZE__, dlab, dlab2, dlab3, dlab4
        .dbyt __BSS_LOAD__, __BSS_RUN__, __BSS_SIZE__, blab, blab2

.segment "DATA"
dlab:   .byte $d1
        .res 2
dlab2:  .byte $d2, $d5

.segment "BSS"
blab:   .res 3

.segment "TAIL"
        .byte $e1, $e2
