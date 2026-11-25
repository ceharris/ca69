; Expressions by a09's precedence, which is C's: the translation adds
; parentheses where ca65 would group otherwise.
        ORG     $1000
TWO     EQU     2
        FCB     6+(TWO+1)*2     ; 12
        FCB     1+2*3           ; 7: * before +
        FCB     1<<2+1          ; 8: + before <<
        FCB     2|1&0           ; 2: & before |
        FCB     6^3&1           ; 7: & before ^
        FCB     1|2^3           ; 1: ^ before |
        FCB     3<4             ; 1
        FCB     1+2<4           ; 1: + before <
        FCB     4==4            ; 1
        FCB     4=4             ; 1
        FCB     4!=4            ; 0
        FCB     3<4==1          ; 1: < before ==
        FCB     1&3==3          ; 1: == before &
        FCB     -2*-3           ; 6
        FCB     ~1&$FF          ; $FE
        FCB     !0,!5           ; 1, 0
        FCB     10%3,10/3       ; 1, 3
        FCB     -7/2&$FF        ; $FD
        FCB     1 + 2           ; blanks around an operator: 3
        FCB     'A','B          ; a character's closing quote is optional
        FCB     %1010,@17,$1F   ; binary, octal, hex
        FDB     %1111111111111111 ; 16 bits, as a09 keeps them
        FDB     $1234>>4,1<<12  ; $0123, $1000
        FDB     TWO*$100+$34    ; $0234
