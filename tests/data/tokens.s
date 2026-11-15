start:  leax table,pcr     ; point at the table
        lda  [,--x]
        bne  :-
@loop:  .byte "hi", $7F, %1010, 0FFh, 'A'
