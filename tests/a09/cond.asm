; Conditional assembly, with -D's values (tr69 -D, a09's -D).
; -D VER=12
; -D PAL=0
        ORG     $3000
        if      VER<11
        FCB     $10
        else
        FCB     $11
        endif
        if      VER>11
        FCB     $12
        if      PAL
        FCB     $50
        else
        FCB     $60
        endif
        endif
        ifn     PAL
        FCB     $70
        endif
        if      VER<20
TARGET  SET     $1234
        else
TARGET  SET     $5678
        endif
        FDB     TARGET
        FCB     VER
