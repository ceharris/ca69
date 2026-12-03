* A stand-in for cocodefs.asm, bas.asm and extbas.asm, which aren't in
* ca69's source: their four ORG blocks, for the manual's coco.cfg.
                ORG         $0000
VARS            RMB         $400            ; BASIC's variables
                ORG         $8000
EXBAS           RMB         $2000           ; the ROMs' addresses
BASIC           RMB         $2000
                ORG         $A000
                FCC         "COLOR BASIC"   ; bas.asm
                JMP         EXBAS
                ORG         $8000
                FCC         "EXTENDED BASIC" ; extbas.asm
                JMP         BASIC
