; The first of two modules, linked with two-lib.s and two.cfg into two.bin.
        .import putc, message, back, __DATA_LOAD__, __DATA_SIZE__
        .export start, count

        .segment "CODE"
start:  ldx     #message        ; WORD: an import
        ldb     #__DATA_SIZE__  ; BYTE: a symbol the configuration defines
        lbsr    putc            ; WRAP16: a call into the other module
        bsr     putc            ; SBYTE
        leay    __DATA_LOAD__,pcr
        ldu     #back           ; an export whose value is an import of ours
        lda     <count          ; DIRECT
        jmp     start

        .segment "DATA"
count:  nop
        nop
