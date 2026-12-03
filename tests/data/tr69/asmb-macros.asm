* Macros: a definition, as comments; a call, as a comment, with its
* label; the lines of its expansion; a call inside a macro, and an
* IF-skip that loops.
        ORG     $100
PAIR    MACRO
        FCB     &1,&2   &1 and &2
        ENDM
N       SET     0
COUNT   MACRO
N       SET     N+1
        PAIR    N,&1
        IF      N<2,-2
        ENDM
START   COUNT   $FF
        END     START
