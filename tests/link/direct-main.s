; Direct page variables shared between modules. Linked with direct-lib.s
; and direct.cfg into direct.bin: the variables are at $0040, and
; references to them use direct addressing.
        .importdp count, ptr    ; defined in direct-lib.s
        .globaldp flag          ; also there
        .import  clear

        .segment "CODE"
start:  jsr     clear
        lda     #10
        sta     count           ; direct
        ldx     #$1234
        stx     ptr
        inc     flag
        ldd     ptr+0           ; a direct symbol plus a constant
        lda     tmp             ; a label in this module's direct segment
        lda     >count          ; forced extended
        ldx     #count          ; an immediate address
        bra     start

        .segment "DPVARS": direct
tmp:    .res    1
