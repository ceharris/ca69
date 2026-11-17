; An export nothing uses still fails the link if its value has an error
; (unused-export.cfg, with unused-zero.s).
        .import zero
        .export bad
bad = 5 / zero
        nop
