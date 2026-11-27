* The 6800's and 6801's mnemonics, and the conveniences, which ASMB
* assembles as 6809 instructions (ABA as PSHS B and ADDA ,S+, TAB as
* TFR A,B and TSTA, ...); the 6800's forms with the register apart
* (LDA A); and REG, a register list as a value for PSHS #.
        ORG     $4000
        ABA
        CBA
        CLC
        CLI
        CLV
        DES
        DEX
        INS
        INX
        SBA
        SEC
        SEI
        SEV
        TAB
        TAP
        TBA
        TPA
        TSX
        TXS
        WAI
        ASLD
        LSRD
        PSHX
        PULX
        LDAD    $1234
        STAD    $1234
        BEC     *
        BES     *
        LBEC    *
        LBES    *
        CLF
        CLZ
        SEF
        SEZ
        LDAA    #1
        LDAB    #2
        STAA    $1234
        STAB    $1234
        ORAA    #1
        ORAB    #1
        LDA A   #1
        LDA B   #1
        ADD A   #1
        ADC B   $10
        STA A   $1234
        ASL A
        CLR B
        PSH A
        PUL B
        PSHA
        PULB
        PSHB
        PULA
        CPX     #1
        CMP A   #1
        SUB B   ,X
        NEG A
RL      REG     A,B,Y,U,DP
        PSHS    #RL
        PULS    #RL
        PSHS    A,B,Y,U,DP
        PSHS    #$FF
        END
