* Instructions and the sizes ASMB gives their operands: a known address
* in the direct page is direct, a forward reference extended (or a
* 16-bit offset); a known offset is 5, 8 or 16 bits, and 0 none; < and
* > force; SETDP moves the page, and without a page turns direct
* addressing (and <) off.
ZP      EQU     $10
EXT     EQU     $1234
        ORG     $3000
START   LDA     ZP
        LDA     EXT
        LDA     >ZP
        LDA     FWDZ
        LDA     <FWDZ
        LDA     FWDE
        LDA     ,X
        LDA     0,X
        LDA     ZERO,X
        LDA     [0,X]
        LDA     1,X
        LDA     15,X
        LDA     16,X
        LDA     -16,X
        LDA     -17,X
        LDA     127,X
        LDA     128,X
        LDA     FWDZ,X
        LDA     FWD1,X
        LDA     <1,X
        LDA     >1,X
        LDA     <0,X
        LDA     0,X+
        LDA     0,X++
        LDA     0,-X
        LDA     ,--X
        LDA     [1,X]
        LDA     [,X]
        LDA     [0,X++]
        LDA     START,PCR
        LDA     NEAR,PCR
        LDA     FAR,PCR
        LDA     <START,PCR
        LDA     >START,PCR
        LDA     5,PC
        LDA     [START,PCR]
        LDA     [$1234]
        LDA     A,X
        LDA     D,Y
        JMP     START
        JMP     ZP
        JSR     FWDZ
        BRA     START
        LBRA    START
        LDA     #1
        LDD     #EXT
NEAR    NOP
        SETDP   $30
        LDA     $3001
        LDA     $10
        LDA     <$3005
        SETDP
        LDA     $10
        LDA     <$10
        SETDP   0
        LDA     $10
FWDZ    EQU     $20
FWDE    EQU     $4000
FWD1    EQU     1
ZERO    EQU     0
        ORG     $3200
FAR     NOP
        END     START
