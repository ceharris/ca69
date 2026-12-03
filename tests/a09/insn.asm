; Instructions and the sizes a09 chooses for their operands.
        ORG     $4000
START   LDA     #$12
        LDD     #$1234
        LDA     $10             ; direct: page 0
        LDA     $1234           ; extended
        LDA     >$10            ; forced extended
        LDA     <$1234          ; forced direct: the low byte
        LDA     ,X
        LDA     0,X             ; a 5-bit offset of 0, not ,X
        LDA     [0,X]           ; an 8-bit offset of 0
        LDA     5,X
        LDA     -100,Y
        LDA     1000,U
        LDA     <<0,S
        LDA     A,X
        LDA     B,Y
        LDA     D,U
        LDA     ,X+
        LDA     ,X++
        LDA     ,-Y
        LDA     ,--Y
        LDA     [,X++]
        LDA     [$1234]
        LEAX    [$1234]         ; extended indirect is indexed, so an LEA takes it
        LEAY    [START]
        LEAS    [$1234]
        LEAU    [$1234]
        LDA     LATER           ; a name defined later: extended
        LDA     LATER,X         ; and a 16-bit offset
        LEAX    START,PCR       ; backward: a09 sizes a forward PCR differently in its two passes
        LDA     #LOW            ; known: a byte
        JSR     SUB
        BRA     START
        LBRA    START
        TFR     A,B
        EXG     X,Y
        PSHS    A,B,X
        PULS    A,B,X,PC
SUB     RTS
LATER   EQU     $20
LOW     EQU     $33
MSG     FCC     "OK"
