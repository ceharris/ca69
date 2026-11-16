; Included twice by cond.s; the guard keeps the second copy out.
        .ifndef GUARDED_INC
GUARDED_INC = 1
        swi
        .endif
