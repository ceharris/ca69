; A table of sprites, each a structure, and the states one can be in.
        .enum   state
        idle                    ; 0
        moving                  ; 1
        hit     = 8
        gone                    ; 9
        .endenum

        .struct sprite
        xpos    .word
        ypos    .word
        kind    .byte
        .union                  ; one of these, sharing a byte
        speed   .byte
        timer   .byte
        .endunion
        name    .byte 6         ; six bytes
        .endstruct

        .bss
player: .tag    sprite          ; one sprite's space
enemies:
        .res    4 * .sizeof(sprite)

        .code
        ldx     #enemies
        lda     #state::moving
        sta     sprite::kind,x
        ldd     sprite::xpos,x
        leax    .sizeof(sprite),x       ; the next sprite
        ldb     #.sizeof(sprite::name)
