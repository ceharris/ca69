; The small directives: .addrsize, .time, .debuginfo, .pagelength and .end.
; (.version is ca69's own; .fatal fails the build.)

k1      =       5
k2      =       $1234
k3      =       k1 * 2
top:
@local: .byte   .addrsize(@local)
        .proc   pp
inner:  .byte   0
        .endproc
after   =       top + 1

; .addrsize: 1 for direct (zero page) values, 2 for absolute ones.
        .byte   .addrsize(k1), .addrsize(k2), .addrsize(k3), .addrsize(top)
        .byte   .addrsize(pp::inner), .addrsize(pp)
        .byte   .addrsize(after), .addrsize(::k1)

; .time: seconds since 1970.
        .byte   .time > 1700000000, .time - .time

; .debuginfo and .pagelength change nothing in the image.
        .debuginfo +
        .debuginfo off
        .debuginfo
        .pagelength 40
        .pagelength unlimited

; .end, here in an included file: nothing after it is read, not even the
; rest of its line or of the file that included it.
        .byte   1
        .include "small.inc"
        .byte   2
        this isn't read: .sprintf(
