; Translated by tr69 from hello.asm (as9 dialect).
         .setcpu "6809"
; Print a message through the monitor
CPUTS    =    $854D
         .SEGMENT "ORG_1000"
         .ORG $1000
START:   LDX  #MSG      ; POINT AT THE TEXT
         JSR  CPUTS
         RTS
MSG:     .BYTE "HELLO"
         .BYTE $0A, 0
         .SEGMENT "ORG_2000"
         .ORG $2000
BUF:     .RES 64        ; SCRATCH
LEN      =    *-BUF
