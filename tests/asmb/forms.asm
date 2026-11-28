* Operand forms from the 6800's sources and ASMB's 16 bits: an index
* register alone (X is ,X), the accumulator apart in any case, with a
* comment after it, offsets as 16 bits signed ($FFFF,X is -1,X), and
* ,PC offsets of 8 and 16 bits.
NEG1    EQU     $FFFF
        ORG     $0200
        STA     X
        LDA     Y
        LDA     U
        LDA     S
        LDA     [X]
        LDA A   X
        CMP B   X
        JMP     X
        lda a   #1
        BIT A   #1
        INC A   the comment
        TST B
        PSH B   another
        LDA     $FFFF,X
        LDA     NEG1,X
        LDA     $FFF0,X
        LDA     $FF80,X
        LDA     $FF7F,X
        LDA     $8000,X
        LDA     [$FFFF,X]
        LDA     $FF,PC
        LDA     -1,PC
        LDA     $FFFF,PCR
        LEAX    [FAR]
FAR     FDB     0
        END
