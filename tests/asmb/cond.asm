* IFs whose conditions depend on addresses, which ca69 tests as it
* assembles (ca69's .if), with ERR in a branch that isn't assembled,
* beside IFs on values known before them.
VER     EQU     2
        ORG     $2000
        NOP
        IF      *>$2FFF
        ERR     PROGRAM TOO LONG
        ENDIF
        IFN     *=$2001
        ERR     WRONG ADDRESS
        ELSE
        FCB     1
        IF      VER=2
        FCB     2
        ELSE
        FCB     3
        ENDIF
        ENDIF
        IF      VER=2
        IF      *<$2100
        FDB     *
        ENDIF
        ENDIF
        END
