; Translated by tr69 from a09-first.asm, a09-second.asm (a09 dialect).
        .setcpu "6809"
        .case -
VER     = 2             ; from -D
; The first file: lines for some versions only, and END.
        .SEGMENT "ORG_1000"
        .ORG    $1000
;       if      VER<2
; OLD     FCB     1               ; version 1
;       else
NEW:    .BYTE   2               ; later versions
;       endif
Value_1 =       3
      ; END
;       FCB     $EE             ; after END: not read
; The second file, read after the first's END.
        .BYTE   VALUE_1         ; names are case-insensitive
        RTS
