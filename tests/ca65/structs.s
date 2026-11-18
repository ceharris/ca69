; Structures, unions and enums: members' offsets and sizes, .tag, and the
; sizes of labels. (.word and .dword are fine as members' storage: they
; give a size, not bytes.)
        .struct inner
i1      .byte
i2      .dbyt
        .endstruct

        .struct pt
xx      .word
yy      .byte
        .union
u1      .byte
u2      .dword
        .endunion
arr     .byte   3
        .res    2                       ; a member without a name
tg      .tag    inner 2
        .endstruct
        .byte   pt::xx, pt::yy, pt::u1, pt::u2, pt::arr, pt::tg, .sizeof(pt)
        .byte   .sizeof(pt::xx), .sizeof(pt::u2), .sizeof(pt::arr)
        .byte   .sizeof(pt::tg), .sizeof(inner)

; Nested: an anonymous one continues the offsets; a named one is a
; structure of its own, from 0, but its size counts in the one around it.
; A member can name a nested one.
        .struct outer
hd      .byte
        .struct
an1     .byte
an2     .addr
        .endstruct
        .struct nn
n1      .byte
n2      .byte
        .endstruct
mem     .union
m1      .byte
m2      .dbyt
        .endunion
tl      .byte
        .endstruct
        .byte   outer::an1, outer::an2, outer::nn::n2, outer::mem, outer::m2
        .byte   outer::tl, .sizeof(outer), .sizeof(outer::nn), .sizeof(outer::mem)

; .org moves the next member, and doesn't change the size.
        .struct orgd
o1      .byte
        .org    10
o2      .byte
o3      .word
        .endstruct
        .byte   orgd::o1, orgd::o2, orgd::o3, .sizeof(orgd)

; An anonymous structure at file scope, and a union by itself.
        .struct
fs1     .byte
fs2     .dbyt
        .endstruct
        .union  un
ub      .byte
ud      .dword
        .endunion
        .byte   fs1, fs2, un::ub, un::ud, .sizeof(un)

; Conditionals and macros in a structure.
        .macro  pair nm
nm      .byte   2
        .endmacro
        .struct cm
c1      .byte
        .if     0
c2      .word
        .else
c3      .byte
        .endif
        pair    c4
c5      .byte
        .endstruct
        .byte   cm::c3, cm::c4, cm::c5, .sizeof(cm), .sizeof(cm::c4)

; Enums, named and not; a value can be any expression.
        .enum   col
red
green   =       5
blue
        .endenum
        .enum
e0
e1      =       e0 + $20
e2
e3      =       start + 2
e4
        .endenum
        .byte   col::red, col::green, col::blue, e0, e1, e2
        .dbyt   e3, e4

; In a scope.
        .proc   pr
        .struct st
s1      .byte
s2      .byte
        .endstruct
        .byte   st::s2
        .endproc
        .byte   pr::st::s2, .sizeof(pr::st), .sizeof(pr)

; .tag reserves a structure's size, uninitialized; a label's size is the
; bytes of its line.
start:  .byte   1, 2, 3
empty:
p1:     .tag    inner
p2:     .tag    pt, 2
        .byte   .sizeof(start), .sizeof(empty), .sizeof(p1), .sizeof(p2)
        .dbyt   p2 + pt::arr - start
@loc:   .byte   0, 0
        .byte   .sizeof(@loc)
sw:     .segment "DATA"
        .byte   9
        .segment "CODE"
        .macro  two
        .byte   7, 8
        .endmacro
mc:     two
        .byte   .sizeof(sw), .sizeof(mc)
