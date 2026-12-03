* Macros, expanded by tr69: parameters (&1-&9, and &0, the call's label,
* which is also defined), "\&", parameters between '"'s, parameters in
* names, strings and comments, names read in any case, a macro that
* replaces a mnemonic, a definition inside a macro, RPT before a call,
* IFC on a parameter, and comment and blank lines in a definition. Each
* call gives every parameter its macro uses: ASMB puts text left from
* earlier calls in for the others (checked), not the manual's nothing.
        ORG     $1000
* the names that parameters make
LVAR1   EQU     $2000
LVAR2   EQU     $2010
MVAL    EQU     $0F
*
PUT     MACRO
* a comment line, which ASMB drops

        LDX     #L&1    a name made with a parameter: &1
        STX     &2
        FCC     "&1"
        FCB     MVAL\&3,1&3
        ENDM
        PUT     VAR1,$3000,0
        PUT     VAR2,"$3002",2
*
* &0: the call's label is defined, and given as &0
SELF    MACRO
        LDD     #&0
        LDA     #&1
        ENDM
HERE    SELF    7
        FDB     HERE
*
* names in any case; a macro that replaces a mnemonic
inc4    MACRO
        RPT     4
        INCA
        ENDM
        INC4
        Inc4
SWI     MACRO
        FCB     $3F,$3F
        ENDM
        SWI
*
* a definition inside a macro (a call inside one is an error in ASMB's
* second pass, checked)
OUTER   MACRO
INNER   MACRO
        FCB     \&1,&1
        ENDM
        ENDM
        OUTER   1
        INNER   2
*
* RPT before a call
        RPT     3
        SWI
*
* IFC on a parameter
ADDS    MACRO
        LDD     &1
        IFC     &2,+1
        ADDD    #1
        ENDIF
        IFNC    '&2',''
        FCC     /&2/
        ENDIF
        ENDM
        ADDS    #5,+1
        ADDS    #6,0
        END     $1000
