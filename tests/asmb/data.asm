* Data and directives: FCC with strings and values mixed, FCB, FDB,
* RMB, RPT (the next line, again), SET, the conditionals (IF, IFN, IFC,
* IFNC, ELSE, ENDIF, nested), the listing's directives, and END with a
* transfer address, after which nothing is read.
        NAM     DATA TEST
        TTL     TITLE
        STTL    SUB
        OPT     NOP,CON
        SPC     2
        PAG
        ORG     $5000
        FCC     'ABC'
        FCC     /X Y/
        FCC     .A,B.
        FCC     'S1',0,'S2'
        FCC     $04,LAB,/DEL/
        FCC     'CR',$D,$A
        FCC     1,2
        FCC     "Q"
LAB     EQU     7
        RMB     3
        FCB     1
        RPT     3
        NOP
        RPT     2
        FCB     *
CNT     SET     1
CNT     SET     CNT+1
        FCB     CNT
        IF      CNT=2
        FCB     $AA
        ELSE
        FCB     $BB
        ENDIF
        IFN     CNT=2
        FCB     $CC
        ENDIF
        IFC     ABC,ABC
        FCB     $11
        ENDIF
        IFC     'A B','A B'
        FCB     $12
        ENDIF
        IFNC    X,Y
        FCB     $13
        ENDIF
        IFC     ,
        FCB     $14
        ENDIF
        IF      1
        IF      0
        FCB     $15
        ELSE
        FCB     $16
        ENDIF
        ENDIF
        FDB     1,2
        END     $5000
        FCB     $77
