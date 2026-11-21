; A library member that the program doesn't need.
        .export getc

        .segment "CODE"
getc:   lda     $e001
        rts
