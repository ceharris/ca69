* IF-skips, EXITM and DUP in macros, as ASMB follows them: a skip
* forwards, backwards (a loop, with SET), past either end, with IF, IFN,
* IFC and IFNC; an IF-skip in a branch ASMB skips, which nests as an IF;
* EXITM inside an IF; DUP with a count from a parameter.
        ORG     $1000
* forwards; comment and blank lines don't count
FWD     MACRO
        IF      &1,1
        FCB     1
* not counted

        FCB     2
        IFN     &1,+1
        FCB     3
        FCB     4
        ENDM
        FWD     0
        FWD     1
* backwards: a loop
CNT     SET     0
LOOP    MACRO
CNT     SET     CNT+1
        FCB     CNT
        IF      CNT<&1,-2
        FCB     $EE
        ENDM
        LOOP    5
        LOOP    7
* past the end, and before the start
ENDS    MACRO
        FCB     $44
N       SET     N+1
        IF      N<3,-50
        IFC     &1,YES,50
        FCB     $45
        ENDM
N       SET     0
        ENDS    YES
N       SET     0
        ENDS    NO
* IFNC with a count, and an IF-skip in a skipped branch
SK      MACRO
        IF      0
        IF      1,1
        FCB     $50
        ENDIF
        FCB     $51
        ENDIF
        IFNC    &1,YES,1
        FCB     $52
        FCB     $53
        ENDM
        SK      YES
        SK      NO
* EXITM in an IF
XYZ     MACRO
        FCB     $60
        IFNC    &2,YES
        EXITM
        ENDIF
        FCB     $61
        ENDM
        XYZ     "PARAMETER 1",YES
        XYZ     "PARAMETER 1","YES"
        XYZ     0,YES
        XYZ     JUNK,NO
        XYZ     JUNK
        IF      1
        FCB     $62
        ENDIF
* DUP
SHL     MACRO
        DUP     &1
        ASLB
        ROLA
        ENDD
        FCB     $71
        ENDM
        SHL     3
        SHL     1
        END
