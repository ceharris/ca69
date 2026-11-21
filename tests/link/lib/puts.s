; A library member: puts, which needs putc.
        .import putc
        .export puts

        .segment "CODE"
puts:   lda     ,x+
        beq     done
        jsr     putc
        bra     puts
done:   rts
