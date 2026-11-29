* SETDP: ca69's .setdp, so that addresses after code (which tr69 can't
* work out) in the page are direct, as in ASMB; < before an address
* outside the page keeps its low byte (ASMB warns); a name defined later
* is extended; and SETDP without a page turns direct addressing off.
        SETDP   $C1
        ORG     $C100
START   BRA     MAIN
FLAG    FCB     0
COUNT   RMB     2
MAIN    CLR     FLAG
        LDD     COUNT
        INC     LATER
        LDA     <$1234
        LDA     $C1FF
        LDA     $10
        JMP     DONE
        SETDP
        LDA     FLAG
        LDA     <FLAG
        SETDP   0
        LDA     $10
        LDA     FLAG
LATER   FCB     0
DONE    RTS
        END     START
