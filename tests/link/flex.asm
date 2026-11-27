* ld69's FLEX binaries (format = flex) against ASMB's: flex.s is this
* program in ca69's syntax, and flex.cmd is the binary ASMB makes from
* this source (tools/asmbref.py). A run of more than 255 bytes, a gap,
* a second origin, and a transfer address.
        ORG     $0100
START   LDX     #TABLE
        LDA     #3
LOOP    STA     ,X+
        DECA
        BNE     LOOP
        JMP     $CD03
        RMB     4
TABLE   FDB     $1234
        RPT     100
        FDB     *
        ORG     $0400
        FCC     'HELLO',4
        END     START
