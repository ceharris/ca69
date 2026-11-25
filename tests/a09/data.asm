; Data, names and comments.
        ORG     $2000
A.B     EQU     $41             ; a name with a '.'
Mixed   EQU     3
LBL:    FCB     MIXED,mixed     ; names are case-insensitive
        FCB     "ab",0,"c"      ; strings in FCB
        FCB     A.B             ; 'A'
        FDB     $1234,LBL
        FCW     $5678           ; FCW is FDB
        FCC     /HI/
        FCC     "a b"
        FCS     "FOR"           ; the last character's high bit set
        FCS     /X/
        RZB     2               ; two zero bytes
        FILL    $55,3
SPACE   RMB     4
        FCB     $300 comment without a ';': a09 keeps the low byte
        FDB     $12345          ; and the low 16 bits
NUM     SET     1
        FCB     NUM
NUM     SET     NUM+1           ; set twice: a variable
        FCB     NUM
* A comment line
        NAM     TEST
        END
        FCB     $EE             ; after END: not assembled
