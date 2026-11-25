; hello.s: greet the terminal, then echo what is typed.
        .include "board.inc"
        .import serial_init, serial_getc, serial_putc, serial_puts

        .code
reset:  lds     #STACK_TOP
        jsr     serial_init
        ldx     #greeting
        jsr     serial_puts
echo:   jsr     serial_getc     ; wait for a character
        jsr     serial_putc     ; and send it back
        cmpa    #CR             ; at the end of a line,
        bne     echo
        lda     #LF             ; move down to the next one too
        jsr     serial_putc
        bra     echo

        .rodata
greeting:
        .byte   "Hello from the 6809!", CR, LF, 0

        .segment "VECTORS"
        .word   reset           ; the reset vector, at $FFFE
