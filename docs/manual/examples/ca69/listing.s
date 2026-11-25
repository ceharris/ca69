; A short program, to show a listing.
        .import putc

        .macro  print char
        lda     #char
        jsr     putc
        .endmacro

start:  print   'O'
        print   'K'
        bra     start

        .bss
buffer: .res    6

        .code
        .org    $FFFE
        .word   start
