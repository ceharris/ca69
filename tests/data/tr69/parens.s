; Translated by tr69 from parens.asm (as9 dialect).
          .setcpu "6809"
; Parentheses, as an extension (--dialect-feature parentheses).
X         =    (2+3)*4       ; 20, as in as9 order
          .SEGMENT "ORG_0010"
          .ORG $10
L:        LDA  #2+(3*4)      ; 14
          LDB  #.LOBYTE((*-L)/2+$7F) ; an expression of msbasic.s
          .BYTE X, (X-1)
