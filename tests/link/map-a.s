; The map file test (map.map, map-verbose.map), with map-b.s and map.cfg.
        .import ext
        .export start, data2
        .exportdp zp1
        .segment "ZEROPAGE": direct
zp1:    .res 2
        .segment "CODE"
start:  lda #1
        lda ext
        jmp start
        .res 3
        .segment "DATA"
data2:  .byte "hello"
        .align 4                ; DATA's alignment: 4
local1: .word 0
