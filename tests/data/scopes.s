; Scopes in an object file: exports by their names alone (one from a
; .proc, one from the file's scope exported in a .scope), the same name
; imported in two scopes (one import), and with -g, the debug information:
; scopes, lines and symbols.
        .proc   reset
        .export reset_count
        .import putc
reset_count = 3
inner:  jsr     putc
@loop:  bra     @loop
        .endproc

        .scope  io
        .export shared
        .import putc
        jsr     putc
inner:  rts
        .scope
deep:   nop
        .endscope
        .endscope
shared: .byte   .sizeof(reset), .sizeof(io)
