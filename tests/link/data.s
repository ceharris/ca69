; Data directives in relocatable code: values that ld69 fills in. Linked
; with data.cfg into data.bin.
        .import __DATA_LOAD__, __DATA_SIZE__

        .segment "CODE"
start:  ldx     #table
        rts

        .segment "DATA"
table:  .word   start, table, *         ; WORD; '*' is each value's own address
        .addr   msg, __DATA_LOAD__      ; WORD: an import
        .dword  msg, -1                 ; LONG
        .lobytes msg, __DATA_SIZE__     ; BYTE of .lobyte(...)
        .hibytes msg, start             ; BYTE of .hibyte(...)
        .byte   end - table             ; a constant
msg:    .asciiz "hi", "!"
end:
