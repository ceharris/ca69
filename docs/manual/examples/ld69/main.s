; Start the board: set up the stack and the variables, then say hello.
        .export reset
        .import acia_init, acia_puts
        .import __STACK_TOP__
        .import __DPVARS_RUN__
        .import __DATA_LOAD__, __DATA_RUN__, __DATA_SIZE__
        .import __BSS_RUN__, __BSS_SIZE__

        .code
reset:  lds     #__STACK_TOP__
        lda     #.hibyte(__DPVARS_RUN__)
        tfr     a,dp
        .setdp  "DPVARS"
        ldx     #__DATA_LOAD__   ; copy DATA from ROM to RAM
        ldy     #__DATA_RUN__
        ldu     #__DATA_SIZE__
        beq     @clear
@copy:  lda     ,x+
        sta     ,y+
        leau    -1,u
        bne     @copy
@clear: ldx     #__BSS_RUN__     ; clear BSS
        ldu     #__BSS_SIZE__
        beq     @hello
@zero:  clr     ,x+
        leau    -1,u
        bne     @zero
@hello: jsr     acia_init
        ldx     message          ; a pointer in RAM, set from DATA
        jsr     acia_puts
@stop:  bra     @stop

        .rodata
greeting:
        .asciiz "Hello, 6809"

        .data
message:
        .word   greeting         ; copied to RAM by reset

        .bss
line:   .res    32               ; a line typed in, cleared by reset

        .segment "VECTORS"
        .word   reset
