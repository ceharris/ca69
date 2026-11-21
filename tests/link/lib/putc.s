; A library member: putc.
        .export putc

        .segment "CODE"
putc:   sta     $e000
        rts
