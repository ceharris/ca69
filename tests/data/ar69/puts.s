; A member for the ar69 tests: puts, using putc.
        .import putc
        .export puts
puts:   lda ,x+
        beq done
        jsr putc
        bra puts
done:   rts
