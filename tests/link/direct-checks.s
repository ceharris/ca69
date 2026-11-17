; Linked with direct-lib.s to show ld69's address-size checks (see
; tests/CMakeLists.txt).
        .importdp clear         ; absolute in direct-lib.s: a warning

        .segment "CODE"
start:  lda     clear

.ifdef ABSOLUTE_VARS
        .segment "DPVARS"       ; direct in direct-lib.s: an error
.else
        .segment "DPVARS": direct
.endif
tmp:    .res    1
