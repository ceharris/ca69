; Included by macro.s.
        .macro  load v
        .ifndef VALUE
        .include "inc/defs.inc"         ; relative to macro.s, the caller
        .endif
        lda     #v
        .endmacro
