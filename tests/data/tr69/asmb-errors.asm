LONGLABEL FCB   1
        FDB     LONGLA
        LIB     NOFILE
        IF      *>1
INSIDE  NOP
        ENDIF
        IF      1,2
        MACRO
        IF      LATER
        ENDIF
LATER   EQU     1
BAD:    NOP
LONGLAB2 FCB   2
