* Parentheses, as an extension (--dialect-feature parentheses).
X         EQU  (2+3)*4         20, as in as9 order
          ORG  $10
L         LDA  #2+(3*4)        14
          LDB  #(*-L)/2+$7F    an expression of msbasic.s
          FCB  X,(X-1)
