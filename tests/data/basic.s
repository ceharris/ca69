; Assembled by the ca69_dump_code test.
value = $12
start:  lda #value
        lda <$1234
        ldx end
        swi2
end:    nop
