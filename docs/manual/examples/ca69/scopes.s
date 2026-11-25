; Two routines with names of their own, and the ACIA's registers.
        .export print, delay

newline = $0A

        .scope  acia
status  = $A000
data    = $A001
        .endscope

        .proc   print           ; X points at a string, ending in 0
@next:  lda     ,x+
        beq     @done
        jsr     putc
        bra     @next
@done:  lda     #newline        ; found in the scope around
        jsr     putc
        rts
putc:   sta     acia::data      ; print::putc
        rts
        .endproc

        .proc   delay           ; B times around the loop
@loop:  decb
        bne     @loop           ; delay's own @loop
        rts
        .endproc

size    = .sizeof(print)        ; the bytes print takes
