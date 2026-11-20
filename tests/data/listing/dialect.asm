* A legacy source, listed through its translation.
COUNT     EQU  3
          ORG  $1000
START     LDA  #COUNT       three
          OPT  nol
          FCB  1,2,3        not listed
          OPT  l
          FCC  "AB"
          BRA  START
