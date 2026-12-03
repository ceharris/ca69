        MACRO
        FCB     1
        ENDM
TWO     MACRO
        FCB     &1,&2
        ENDM
TWO     MACRO
        ENDM
        TWO     1
        EXITM
        DUP     2
        ENDD
        ENDM
LONGMAC1 MACRO
        NOP
        ENDM
        LONGMAC2
SKIP    MACRO
        IF      *>1,1
        NOP
        ENDM
        SKIP
BADDUP  MACRO
        DUP     300
        NOP
        ENDD
        ENDM
        BADDUP
OPEN    MACRO
        NOP
