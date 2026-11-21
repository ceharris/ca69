; Code and data that load in ROM and run in RAM (run.cfg): the ROM's
; reset code copies RAMCODE and DATA to where they run, using the
; symbols ld69 defines for them, then calls the copied code. Linked into
; run.bin, which is checked against lwasm (run.cfg says how).
        .import __RAMCODE_LOAD__, __RAMCODE_RUN__, __RAMCODE_SIZE__
        .import __DATA_LOAD__, __DATA_RUN__, __DATA_SIZE__

        .segment "CODE"
reset:  lds     #$0200
        ldx     #__RAMCODE_LOAD__
        ldu     #__RAMCODE_RUN__
        ldy     #__RAMCODE_SIZE__
        bsr     copy
        ldx     #__DATA_LOAD__
        ldu     #__DATA_RUN__
        ldy     #__DATA_SIZE__
        bsr     copy
        jsr     ramcode         ; runs in RAM
        bra     reset

copy:   lda     ,x+             ; copy Y bytes from X to U
        sta     ,u+
        leay    -1,y
        bne     copy
        rts

putc:   sta     $FF00
        rts

        .segment "RAMCODE"
ramcode:
        ldx     #message        ; DATA's address in RAM
next:   lda     ,x+
        beq     done
        lbsr    putc            ; from RAM to ROM: ld69 works it out
        bra     next
done:   inc     count
        rts

        .segment "DATA"
message:
        .byte   "hi", 0
count:  .byte   0

        .segment "VECTORS"
        .word   reset
