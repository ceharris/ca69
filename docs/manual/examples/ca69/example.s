        .import putc
start:  lda     #'A'
        jsr     putc
        bra     start
