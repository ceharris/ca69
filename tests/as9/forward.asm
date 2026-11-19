* Forward references, which as9 gives the largest form, and the
* operands it reads more leniently than ca69 does.
         ORG  $1000
TOP      LDA  FWDDP           a direct-page address, defined later: extended
         STA  FWDDP+1
         JMP  FWDDP
         CLR  FWDDP
         LDA  <FWDDP          unless forced direct
         LDA  FWDOFF,X        a small offset, defined later: 16 bits
         LDA  FZERO,Y         even 0
         LDA  <FWDOFF,U       unless forced
         LDA  [FWDOFF,S]
         LEAX NEAR,PCR        a near address, defined later: 16 bits
         LDA  NEAR,PC
         LDA  <NEAR,PCR
         LDX  #NEAR           no size to choose
         LDA  #FWDDP
         BRA  NEAR
         LDA  FWDDP+TOP-TOP   one symbol defined later is enough
NEAR     NOP
FWDDP    EQU  $40
FWDOFF   EQU  5
FZERO    EQU  0
         LDA  FWDDP           defined now: direct
         LDA  FWDOFF,X
         LEAX NEAR,PCR
* What as9 reads that ca69 wouldn't.
         LEAX #1,X            '#' before an indexed operand
         CLR  #$40            '#' before a value: direct
         LBRA #TOP            '#' before a target
         BNE  #NEAR
         LDA  0,X+            an offset of 0 with an increment
         LDA  ,PC             no offset from PC
         TFR  PC,D
