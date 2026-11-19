* ORG blocks.
COUNT    EQU  2
EARLY    LDA  #1              before any ORG: at 0
         RTS
EARLYV   RMB  1
BEFORE   ORG  $100            this label is at the end of the block before
DATA     FCB  1,2
         RMB  COUNT
TAIL     FCB  3
         ORG  $FFF2           space only, under the vectors
VECTOR   RMB  2
         ORG  $FFF0           the vectors
         FDB  EARLY,DATA,TAIL,VECTOR
         FDB  $1111,$2222,$3333,$4444
         ORG  $100            the same address again: a new block
         FCB  $AA
HERE     EQU  *               '*' in an EQU
         FCB  HERE
         ORG  COUNT*$800      an address worked out
         FDB  *
