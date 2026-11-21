; A library member the program needs only when -u crlf forces it.
        .import putc
        .export crlf

        .segment "CODE"
crlf:   lda     #$0d
        jsr     putc
        lda     #$0a
        jmp     putc
