; Included by main.s: finds deep.inc next to this file, and other.inc
; only through -I.
        .include "deep.inc"
        .include "other.inc"
        swi
