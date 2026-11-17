; Assertions (see tests/CMakeLists.txt): assert.cfg satisfies them, and
; assert-moved.cfg fails the two marked "moved".
        .export  table
start:  ldx     #table
        rts
        .assert start = $E000, error, "start must be at $E000"   ; moved
        .assert * - start = 4, error            ; checked by ca69

        .segment "TABLE"
table:  .byte   1, 2, 3
        .assert table & $FF = 0, ldwarning, "table isn't page aligned" ; moved
        .assert table > start, lderror          ; always true
