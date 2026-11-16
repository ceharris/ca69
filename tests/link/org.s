; Code assembled for RAM with .org, kept in the ROM image and copied to RAM
; to run. Linked with org.cfg into org.bin. Labels in the .org region are
; constants; branches between it and relocatable code are left for ld69.

        .segment "CODE"
start:  ldx     #image          ; copy the RAM code from the ROM
        ldu     #ramcode
        ldb     #size
copy:   lda     ,x+
        sta     ,u+
        decb
        bne     copy
        jsr     ramcode
        bra     start

image:  .org    $0400           ; the bytes stay here; addresses are RAM's
ramcode:
        lda     #3
loop:   deca                    ; branches within the region are known
        bne     loop
        ldx     #ramcode        ; a constant
        lbsr    putc            ; from RAM to ROM: ld69 works it out
        jmp     putc
        rts
        .reloc
size = * - image

putc:   sta     $FF00
        rts

        .segment "DATA"
table:  .word   ramcode, loop, putc, *
