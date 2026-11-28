* -D A=$41
* -D C=HELLO
* ASMB's command-line parameters (tr69's -D): &A, &B and &C replaced
* in each line by their texts, or by nothing if not given, and \& for
* an & that stays.
        ORG     $6000
        FCB     &A
        FCC     /&C/
        FCC     /&B/,0
        FCC     /\&A/
        FCC     /&X/
        IFC     &B,
        FCB     1
        ENDIF
        IFNC    &C,HELLO
        FCB     2
        ENDIF
LAB&C   EQU     &A+1
        FDB     LABHELLO
        END
