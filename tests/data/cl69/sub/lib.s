; Exports foo, which main.s calls.
        .export foo
        .segment "CODE"
foo:    lda     #VALUE
        rts
