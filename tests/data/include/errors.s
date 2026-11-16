; Each line has an error; the ca69_include_* tests check one each.
        .include "nope.inc"
        .incbin "inc/bytes.bin", 5
        .incbin "inc/bytes.bin", 1, 4
        .include "inc/bad.inc"
        .include "inc/defs.inc" junk
        .include "inc/self.inc"
        .incbin "missing.bin"
