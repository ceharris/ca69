; S-records and Intel HEX (hex-srec.cfg, hex-ihex.cfg): only initialized
; bytes are written, in records of at most 16 bytes, each run of them
; starting a new record.
        .export start
        .segment "BSS"
buf:    .res 5                  ; bss: not written
        .segment "DATA"
msg:    .byte "hello, world", 0, 1, 2, 3, 4, 5  ; 18 bytes: two records
        .segment "CODE"
start:  lda #1
        .res 3                  ; uninitialized: a gap
        .res 2, $AA             ; initialized
        ldx #msg
        jmp start
        .segment "VECTORS"
        .word start
