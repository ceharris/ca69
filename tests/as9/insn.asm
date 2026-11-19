* Instructions, with their operands' expressions (backward references
* only: forward ones are sized differently, which a later task covers).
VAR      EQU  $40             a direct-page address
TABLE    EQU  $1234           an extended one
OFF      EQU  5
         ORG  $2000
TOP      NOP                  inherent
         CLRA
         SWI3
         ABX
         LDA  #1              immediate
         LDA  #-1
         LDA  #'*
         LDB  #OFF*2+1
         LDD  #TABLE
         LDX  #TOP
         LDA  #TOP            a label's low byte, as as9 keeps
         CMPX #$8000
         CPX  #TABLE          as9's name for CMPX
         ANDCC #$AF
         ORCC #$50
         CWAI #$EF
         LDA  VAR             direct
         STA  VAR+1
         INC  VAR
         LDA  TABLE           extended
         JSR  TOP
         JMP  TOP
         LDA  <TABLE          forced direct: the low byte
         LDA  >VAR            forced extended
         LDA  ,X              indexed
         LDA  0,X
         LDA  OFF,Y
         LDA  -16,U
         LDA  100,S
         LDA  -129,X
         LDA  TABLE,X
         LDA  <OFF,X
         LDA  >OFF,X
         LDA  ,X+
         LDA  ,X++
         LDA  ,-Y
         LDA  ,--S
         LDA  A,X
         LDB  B,Y
         LDD  D,U
         LEAX 1,X
         LEAY -1,Y
         LEAS OFF,S
         LEAU ,X
         LDA  [,X]            indirect
         LDA  [OFF,Y]
         LDA  [,X++]
         LDA  [D,U]
         LDA  [TABLE]
         LDX  [VAR]
         LDA  TOP,PCR         PC-relative
         LEAX TOP,PCR
         LEAX TABLE,PCR
         LDA  5,PC
         LDA  [TOP,PCR]
BACK     BRA  BACK            branches
         BNE  BACK
         BSR  BACK
         LBRA TOP
         LBEQ BACK
         LBSR TOP
         BRA  AHEAD
AHEAD    PSHS A,B,X           registers
         PULS CC,DP,Y,U,PC
         PSHU D,S
         TFR  X,Y
         EXG  A,B
         TFR  CC,A
         SYS  $21             SWI and a byte
         NEG  VAR
         com  TABLE,x         lower case
         rts
