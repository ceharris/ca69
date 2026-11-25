; Translated by tr69 from greet.asm (a09 dialect).
        .setcpu "6809"
        .case -
VER     = 2             ; from -D
; Point at a greeting: a short one for version 1, a longer one after.
        .SEGMENT "ORG_1000"
        .ORG    $1000
;       if      VER<2
; MSG     FCC     "HELLO"
;       else
MSG:    .BYTE   "HELLO, WORL", $C4 ; the last character's high bit set
;       endif
LEN_MSG =       *-MSG
START:  LDX     #MSG
        LDB     #.LOBYTE(LEN_MSG)
        LDA     <<0,X           ; the first character
        RTS
      ; END
