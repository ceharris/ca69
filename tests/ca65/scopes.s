; Scopes: .proc and .scope, names found in the scopes around them, names
; with scopes, and the size of a scope.
outer   =       1
        .proc   pr
        .byte   outer, later            ; found around the proc
        .byte   mine                    ; the proc's own, defined below
mine    =       3
inner:  .byte   .defined(::outer), .defined(::mine)
@c:     .byte   @c - pr                 ; the proc starts a cheap-local scope
        .endproc
later   =       2
mine    =       9                       ; another symbol: pr::mine is 3
        .byte   mine, pr::mine, pr::inner - pr

        .scope  sc2
        .byte   1, 2
        .segment "DATA"
        .byte   3                       ; not counted in .sizeof(sc2)
        .segment "CODE"
        .byte   4
        .endscope
        .byte   .sizeof(pr), .sizeof(sc2)

; Nested scopes, anonymous scopes, and the file's scope.
        .scope  out1
val     =       $10
        .scope  in1
val     =       $11
        .byte   val, ::val, out1::val, in1::val
        .endscope
        .scope
        .byte   val, in1::val           ; in1 is found in the scope around
        .endscope
        .byte   in1::val, .sizeof(in1)
        .endscope
val     =       $12
        .byte   out1::in1::val, ::out1::val, .sizeof(out1), .sizeof(out1::in1)

; Defining names in other scopes; scopes and symbols are named apart.
        .scope  sc3
::gl    =       $20
        .endscope
sc3::late =     $21
        .byte   gl, sc3::late
sc3     =       $22
        .byte   sc3

; Labels in scopes are addresses like any other.
        .proc   pr2
        .dbyt   pr2, here, * - pr2
here:   .dbyt   pr2::here
        .endproc
        .dbyt   pr2::here, pr2, .sizeof(pr2)
