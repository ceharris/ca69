; A conditional must end in the file it starts in (the ca69_cond_* tests).
        .include "inc/open.inc"
        .if 1
        .include "inc/close.inc"
        .endif
