* A sample as9 source, with CRLF line ends.
CR        EQU  $0D             carriage return
SWI3      EQU  $100
          ORG  $DB00
START     LDA  #CR
          CMPA #'A+1      left to right
          BSR  START
          FCB  CR,*,$80+'R'
          FCC  "OK"
          END
