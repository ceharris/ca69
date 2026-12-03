        ORG     $1000
        if      LATER
        endif
LATER   EQU     1
        MACRO
        BRA     1B
        LEAX    $1234
