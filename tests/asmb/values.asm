* Values tr69 doesn't know (addresses after code), which ca69 works out:
* kept to ASMB's 16 bits, unsigned, where the high bits would matter
* (before /, >> and the relations, and where the value is used).
        ORG     $9000
LOW     NOP
HIGH    NOP
        FDB     HIGH/2,HIGH>>4,-LOW,!HIGH,HIGH*2,HIGH<<1
        FDB     (LOW-HIGH)/2,(LOW-HIGH)>>1,LOW-HIGH,HIGH+$100
        FDB     LOW<HIGH,HIGH<LOW,-LOW<1,!LOW&$FF,!LOW|1
        FDB     (HIGH+$7000)/2,HIGH&$FF00,HIGH|$8000
        FCB     HIGH,LOW-HIGH,!HIGH
DIFF    EQU     LOW-HIGH
NEG     EQU     !HIGH
        FDB     DIFF/2,NEG/2,NEG
        LDX     #-HIGH
        LDA     #HIGH
        LDX     !LOW&$FFFF
        END
