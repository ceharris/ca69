; One module with code in two segments: references and branches between
; them are fixups that ld69 fills in. Linked with one.cfg into one.bin.
        .segment "CODE"
start:  ldx     #table          ; WORD: the address of DATA
        lda     table+1         ; WORD
        ldb     <table          ; DIRECT: its low byte
        bra     next            ; within CODE: resolved by ca69
        lbsr    sub             ; within CODE
next:   bsr     far             ; SBYTE: CODE to DATA
        lbra    far             ; WRAP16
        leax    table,pcr       ; WRAP16 (the 16-bit form, as table is in another segment)
        leay    start-table,x   ; a difference across segments: WORD
        .segment "DATA"
table:  nop
        nop
far:    bra     start           ; SBYTE: DATA back to CODE
        .segment "CODE"
sub:    rts
