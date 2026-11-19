* Data directives and expressions, as as9 reads them.
         NAM  DATA
         TTL  Data directives
         OPT  noc             listing options are comments
CR       EQU  $0D             a hex number
LF       EQU  10              decimal
BITS     EQU  %1010           binary
OCT      EQU  @17             octal
CHAR     EQU  'A              a character, no closing quote
LTR      EQU  2+3*4           left to right: 20
LTR2     EQU  20-2/3          6
MIXED    EQU  7&3|8^1         left to right: 10
MOD      EQU  17%5            2
NEG      EQU  -5+-2*-1        7
ZERO     EQU  0007            leading zeros
VAL$1    EQU  1               '$' in a name
.HIDE    EQU  2               a leading '.'
A.B      EQU  3               '.' inside a name
A_B      EQU  4               the name A.B would become
SWI3     EQU  $4A             named like a mnemonic
         ORG  $1000
START    FCB  CR,LF,BITS,OCT,CHAR
         FCB  LTR,LTR2,MIXED,MOD,NEG,ZERO
         FCB  VAL$1,.HIDE,A.B,A_B,SWI3
         FCB  1, 2,  3        blanks after the commas
         FCB  -1,-128,255     what fits in a byte
         FCB  <$1234          '<' keeps the low byte, quietly
         FCB  'R',$80+'S'     a closing quote ends the list: one byte
         FCB  $80+'T'         and is harmless at the end
         FCB  *,*,*           '*' is the statement's address
         FDB  START,*,*+2     and in FDB
         FDB  $FFFF,-1,65535
         FDB  LTR*LTR,CR*256+LF
         FCC  "Hello"
         FCC  /A"quote"/      a delimiter other than '"'
         FCC  'it'
         FCC  "café"          a byte above $7F
         RMB  2               reserved: no bytes
         ZMB  3
         BSZ  2
         FILL $A5,4
         FILL 'x,2
LABEL    RMB  0
HERE     SPC  1
THERE    PAG
         fcb  $10,$20         lower case
         fdb  $3040
         OPT  s19
         FCB  $1F+$-01        "$" without digits is 0: 0-01
         END
AFTER    FCB  $EE             END doesn't end the source
