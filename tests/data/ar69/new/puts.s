; A newer puts for the ar69 tests (the same member name, puts.o), which
; also exports newline.
        .import putc
        .export puts, newline
puts:   lda ,x+
        beq done
        jsr putc
        bra puts
done:
newline: lda #$0d
        jmp putc
