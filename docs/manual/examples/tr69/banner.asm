* Print a greeting under FLEX, then go back to it.
PSTRNG EQU   $CD1E      FLEX's routine: CR, LF, then the text at X
WARMS  EQU   $CD03      FLEX's warm start
EOT    EQU   4

PRINT  MACRO            print the text at &1
       LDX   #&1
       JSR   PSTRNG
       ENDM

       ORG   $C100
START  PRINT HELLO
       JMP   WARMS
HELLO  FCC   'HELLO FROM FLEX',EOT
       END   START
