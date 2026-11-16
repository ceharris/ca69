; The second of two modules: see two-main.s.
        .import start, count
        .export putc, message, back

        .segment "CODE"
putc:   inc     count           ; WORD: an import
        lda     count+1
        rts
back    = start + 3             ; exported, and defined by an import

        .segment "DATA"
message: nop
        bra     putc            ; SBYTE, within the module but across segments
