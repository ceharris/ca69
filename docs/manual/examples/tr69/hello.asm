* Print a message through the monitor
CPUTS    EQU  $854D
         ORG  $1000
START    LDX  #MSG        POINT AT THE TEXT
         JSR  CPUTS
         RTS
MSG      FCC  /HELLO/
         FCB  $0A,0
         ORG  $2000
BUF      RMB  64          SCRATCH
LEN      EQU  *-BUF
