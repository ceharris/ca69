; SYNTAX TEST "source.ca69" "directives"

        .segment "CODE"
;       ^^^^^^^^ keyword.other.directive.ca69
;                ^^^^^^ string.quoted.double.ca69

        .BYTE   1, 2, $FF
;       ^^^^^ keyword.other.directive.ca69
;                     ^^^ constant.numeric.hex.ca69

table:  .word   :+, *
; <----- entity.name.function.label.ca69
;       ^^^^^ keyword.other.directive.ca69
;               ^^ variable.other.label.unnamed.ca69
;                   ^ keyword.operator.ca69

.proc   print
; <----- keyword.control.block.ca69
;       ^^^^^ entity.name.namespace.ca69
.endproc
; <-------- keyword.control.block.ca69

        .scope  io
;       ^^^^^^ keyword.control.block.ca69
;               ^^ entity.name.namespace.ca69

        .struct Point
;       ^^^^^^^ keyword.control.block.ca69
;               ^^^^^ entity.name.type.ca69

        .tag    Point
;       ^^^^ keyword.other.directive.ca69
;               ^^^^^ entity.name.type.ca69

.macro  print   str, len
; <------ keyword.control.block.ca69
;       ^^^^^ entity.name.function.macro.ca69
;               ^^^ variable.parameter.ca69
;                    ^^^ variable.parameter.ca69
.endmacro
; <--------- keyword.control.block.ca69

        .define WIDTH 40
;       ^^^^^^^ keyword.other.directive.ca69
;               ^^^^^ entity.name.function.preprocessor.ca69

        .if     .defined(DEBUG) .and (WIDTH > 32)
;       ^^^ keyword.control.conditional.ca69
;               ^^^^^^^^ support.function.ca69
;                               ^^^^ keyword.operator.word.ca69
        .elseif .paramcount = 2
;       ^^^^^^^ keyword.control.conditional.ca69
;               ^^^^^^^^^^^ variable.language.ca69
        .endif
;       ^^^^^^ keyword.control.conditional.ca69

        .zeropage
;       ^^^^^^^^^ invalid.illegal.unsupported.ca69

        .paramcount
;       ^^^^^^^^^^^ invalid.illegal.statement.ca69

        .ident("count") = 3
;       ^^^^^^ support.function.ca69
;                       ^ keyword.operator.ca69

        .struct Point
xpos    .word
; <---- variable.other.member.ca69
;       ^^^^^ keyword.other.directive.ca69
pos     .tag    Point
; <--- variable.other.member.ca69
;       ^^^^ keyword.other.directive.ca69
        .endstruct
;       ^^^^^^^^^^ keyword.control.block.ca69

        .myMacro 1
;       ^^^^^^^^ entity.name.function.macro.ca69

        .byte   "a\"b", 0
;       ^^^^^ keyword.other.directive.ca69
;                 ^^ constant.character.escape.ca69

        .feature c_comments
/* A comment
; <-- comment.block.ca69
   on two lines */
;  ^^^^^^^^^^^^^^^ comment.block.ca69
