; The first file: lines for some versions only, and END.
        ORG     $1000
        if      VER<2
OLD     FCB     1               ; version 1
        else
NEW     FCB     2               ; later versions
        endif
Value.1 EQU     3
        END
        FCB     $EE             ; after END: not read
