; -A with an exported start, for -e without a symbol.
        .export start
        .org    $3000
start:  rts
