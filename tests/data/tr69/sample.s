; Translated by tr69 from sample.asm (as9 dialect).
          .setcpu "6809"
; A sample as9 source, with CRLF line ends.
CR        =    $0D           ; carriage return
::SWI3    =    $100
          .SEGMENT "ORG_DB00"
          .ORG $DB00
START:    LDA  #CR
          CMPA #'A'+1   ; left to right
          BSR  START
          .BYTE CR, .LOBYTE(*-1), $80+'R'
          .BYTE "OK"
        ; END
