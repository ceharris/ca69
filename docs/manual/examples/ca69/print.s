; Print a string through the ACIA.
        .import acia_put         ; defined in another module

count   = 3                      ; a constant

        .code
print:  lda     ,x+              ; the next character
        beq     done
        jsr     acia_put
        bra     print
done:   rts
