; .include and .incbin, with files next to this one.
        .include "include.inc"
        .byte   inc_value, here - inc_label
here:   .incbin "include.dat"
        .incbin "include.dat", 2
        .incbin "include.dat", 1, 2
