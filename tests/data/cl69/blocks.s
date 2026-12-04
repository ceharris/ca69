; -A: two blocks, with a gap between them.
        .org    $2006
sub:    lda     #5
        rts
        .org    $2000
        jsr     sub
        rts
