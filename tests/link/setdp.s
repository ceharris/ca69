; .setdp with a direct segment away from page 0. Linked with setdp.cfg
; into setdp.bin: DPVARS is at $2000, and the code sets DP to match.
; setdp-moved.cfg puts DPVARS at $3000, which the assertions marked
; "moved" catch.
        .import  __DPVARS_LOAD__

        .segment "DPVARS": direct
count:  .res    1
ptr:    .res    2

        .segment "CODE"
start:  lda     #.hibyte(__DPVARS_LOAD__)
        tfr     a,dp
        .setdp  "DPVARS"
        clr     count           ; direct, in DPVARS's page
        ldx     #$1234
        stx     ptr
        inc     <$2003          ; moved: a constant, checked against DPVARS
        .setdp  $20
        lda     $2001           ; direct: checked here
        lda     count           ; moved: checked against page $20
        rts
