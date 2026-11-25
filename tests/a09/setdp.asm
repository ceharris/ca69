; SETDP: the direct page a09 assumes. It starts the source because a09
; doesn't reset it between its passes: a direct operand before a later
; SETDP would be sized differently in the second.
        SETDP   $20
        ORG     $5000
        LDA     $2010           ; direct: page $20
        LDA     $10             ; extended
        LDA     <$10            ; forced direct
        SETDP
        LDA     $2010           ; no direct page: extended
        LDA     $10             ; extended too
        LDA     <$2010          ; forced direct still
        LDB     #1
