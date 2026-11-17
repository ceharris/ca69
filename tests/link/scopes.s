; Labels in scopes, in the label file (-Ln) with the names of their scopes.
        .export start
start:  bsr     pr
        bra     start
        .proc   pr
inner:  lda     #1
@c:     rts
        .endproc
        .scope  sc
inner:  nop
        .scope  nested
deep:   nop
        .endscope
        .endscope
