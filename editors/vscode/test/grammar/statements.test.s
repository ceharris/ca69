; SYNTAX TEST "source.ca69" "statements"

; A comment
; <----------- comment.line.semicolon.ca69

start:  lda     #10             ; load
; <----- entity.name.function.label.ca69
;    ^ punctuation.separator.label.ca69
;       ^^^ keyword.other.opcode.6809.ca69
;               ^ keyword.operator.immediate.ca69
;                ^^ constant.numeric.decimal.ca69
;                               ^^^^^^ comment.line.semicolon.ca69

        LDX     table,X
;       ^^^ keyword.other.opcode.6809.ca69
;               ^^^^^ - variable.language.register.ca69
;                     ^ variable.language.register.ca69

        sexw
;       ^^^^ keyword.other.opcode.6309.ca69

@loop:  decb
; <----- entity.name.function.label.ca69
;       ^^^^ keyword.other.opcode.6809.ca69

:       bne     :-
; <- punctuation.separator.label.ca69
;               ^^ variable.other.label.unnamed.ca69

::lda:  nop
; <----- entity.name.function.label.ca69
;       ^^^ keyword.other.opcode.6809.ca69

ldx:
; <--- entity.name.function.label.ca69

cols    = 40
; <---- variable.other.constant.ca69
;       ^ keyword.operator.assignment.ca69
;         ^^ constant.numeric.decimal.ca69

n       .set    n + 1
; <- variable.other.constant.ca69
;       ^^^^ keyword.other.directive.ca69

size    := io::count * 2
; <---- variable.other.constant.ca69
;       ^^ keyword.operator.assignment.ca69
;            ^^ punctuation.accessor.scope.ca69

        print   "Hello", 0
;       ^^^^^ entity.name.function.macro.ca69
;               ^^^^^^^ string.quoted.double.ca69

label:  print
;       ^^^^^ entity.name.function.macro.ca69
