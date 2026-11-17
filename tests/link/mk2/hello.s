; A program for the Mk2's RAM, loaded through the monitor in the emulator
; test (tools/mk2emu): linked by hello.cfg as Intel HEX, typed into the
; monitor's H command, and called with 1000K. It prints a message with
; the ROM's cputs and returns to the monitor.

cputs   = $854D                 ; the ROM's, from mk2.map

        .segment "CODE"
hello:  ldx #message
        jsr cputs
        rts

message:
        .byte "Hello from ca69 and ld69!", 10, 0
