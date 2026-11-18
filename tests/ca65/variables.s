; Variables (.set) and references (.referenced, .ifref, .ifnref, .referto).
        .byte   vv                      ; before the first .set: its value
vv      .set    1
        .byte   vv
vv      .set    vv + 1
        .byte   vv
VV      .SET    7                       ; directives in any case; names aren't
        .byte   vv, VV, .defined(vv)

; A counter in a macro.
        .macro  count
cnt     .set    cnt + 1
        .endmacro
cnt     .set    0
        count
        count
        count
        .byte   cnt

; Cheap locals and names with scopes.
glob:   .byte   0
@v      .set    3
        .byte   @v
@v      .set    4
        .byte   @v
        .scope  sc
        .endscope
sc::sv  .set    5
        .byte   sc::sv
sc::sv  .set    6
        .byte   sc::sv
        .proc   pr
::cnt   .set    ::cnt + 1
        .byte   ::cnt
        .endproc
        .byte   cnt

; References: a use in an expression, an export, or .referto.
        .byte   .referenced(fn), .ref(nope)
        .export fn
        .byte   .referenced(fn)
        .byte   .referenced(f2)
        .global f2
        .byte   .referenced(f2)
        .byte   .referenced(x1)
        .byte   .lobyte(x1), .referenced(x1)
        .ifref  x1
        .byte   $aa
        .endif
        .ifnref x1
        .byte   $bb
        .endif
        .ifnref y1
        .byte   $cc
        .endif
        .if     0
        .byte   y1                      ; not assembled: not a reference
        .endif
        .byte   .referenced(y1), .defined(y1)
        .referto y1
        .byte   .referenced(y1)
        .refto  ::z1
        .byte   .referenced(z1)
@lc:    .byte   .lobyte(@lc), .referenced(@lc)
        .byte   .referenced(vv), .referenced(sc::sv)
        .proc   pr2
        .byte   later                   ; pr2::later until the end
        .endproc
        .byte   .referenced(later)

fn:     .byte   0
f2:     .byte   0
x1      =       $11
y1      =       $22
z1      =       $33
later   =       $44
