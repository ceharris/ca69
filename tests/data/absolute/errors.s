; What -A doesn't allow, each reported once.
first:  nop                     ; before the first .org: reported once
        nop
        .org $1000
        .res 8
        .org $1004              ; overlaps the block before
        nop
        .segment "DATA"
        .reloc
        .data
