; Point at a greeting: a short one for version 1, a longer one after.
        ORG     $1000
        if      VER<2
MSG     FCC     "HELLO"
        else
MSG     FCS     "HELLO, WORLD"  ; the last character's high bit set
        endif
LEN.MSG EQU     *-MSG
START   LDX     #MSG
        LDB     #LEN.MSG
        LDA     0,X             ; the first character
        RTS
        END
