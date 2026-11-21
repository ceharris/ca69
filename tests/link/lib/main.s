; The program of the library link tests: prints a message with puts,
; which a library has (README.md).
        .import puts
        .export start

        .segment "CODE"
start:  ldx     #msg
        jsr     puts
        rts
msg:    .byte   "hi", 0
