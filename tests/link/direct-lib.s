; The direct page variables of direct-main.s, and a routine that clears them.
        .exportdp count
        .export  ptr, clear     ; ptr is direct as a label in DPVARS
        .globaldp flag

        .segment "DPVARS": direct
count:  .res    1
ptr:    .res    2
flag:   .res    1

        .segment "CODE"
clear:  clr     count
        clr     flag
        rts
