; A member for the ar69 tests that exports putc too (a duplicate).
        .export putc, getc
putc:   sta $e001
        rts
getc:   lda $e001
        rts
