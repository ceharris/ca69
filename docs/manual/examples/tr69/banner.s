; Translated by tr69 from banner.asm (asmb dialect).
       .setcpu "6809"
; Print a greeting under FLEX, then go back to it.
PSTRNG =     $CD1E    ; FLEX's routine: CR, LF, then the text at X
WARMS  =     $CD03    ; FLEX's warm start
EOT    =     4

; PRINT  MACRO            print the text at &1
;      LDX   #&1
;      JSR   PSTRNG
;      ENDM

       .SEGMENT "ORG_C100"
       .ORG  $C100
; START  PRINT HELLO
START:
       LDX   #HELLO
       JSR   PSTRNG
       JMP   WARMS
HELLO: .BYTE "HELLO FROM FLEX", EOT
__TRANSFER = START ; END: the transfer address
       .EXPORT __TRANSFER
