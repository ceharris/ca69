; Characters and how text is read.

top:

; The character map: strings in .byte and .asciiz, .strat, and every
; character constant, but not strings in .literal.
        .charmap 'A', $C1
        .byte   'A', "AB"
        .charmap 'A', $11               ; maps $C1, since 'A' is $C1 now
        .byte   'A', $41, .strat("BAB", 1)
        .literal "AB", 'A'
        .asciiz "AB", "B"
        .dbyt   'A'
        .if 'A' = $C1
        .byte   1
        .endif
        .byte   .sprintf("%c", 'A'), .sprintf("%s", "A"), .strlen(.concat("A", "A"))
        .pushcharmap
        .charmap 'B', $22
        .byte   "AB"
        .pushcharmap
        .charmap 'B', $33
        .byte   "B"
        .popcharmap
        .byte   "B"
        .popcharmap
        .byte   "AB"

; Cheap locals: '@' or '?' first, and digits after it.
@1:     .byte   @1 - top
        .localchar '?'
?x:     .byte   .ident("?x") - ?x, .strat(.string(?x), 0)
        .localchar '@'

; The text features.
        .feature string_escapes
        .byte   "a\\b\x41\t\"\x7e", '\'
        .feature string_escapes -
        .byte   "\t"
        .feature c_comments
        .byte   1 /* a comment
        across lines */, 2 /* and another */ + 1
        .feature c_comments off
        .feature underline_in_numbers
        .dbyt   $FF_FF, %1010_0101, 1_000, 1__0, 0F_Fh
        .feature loose_string_term
        .byte   'abc', 'd' + 1, ''
        .feature loose_string_term -, loose_char_term
        .dbyt   "e" + 1
        .byte   "fg"
        .feature loose_char_term off, missing_char_term on
        .byte   'h, 'i' + 1
        .feature missing_char_term -
        .feature at_in_identifiers, dollar_in_identifiers
foo@bar: .byte  foo@bar - top
foo$bar: .byte  foo$bar - top
@lo@c:  .byte   @lo@c - top
        .feature at_in_identifiers -, dollar_in_identifiers -
        .linecont +
        .byte   3, \
                4
        .linecont -
        .feature leading_dot_in_identifiers
.lab:   .byte   .lab - top, .lobyte(.lab - top)
        .feature leading_dot_in_identifiers -

; .case - makes names case-insensitive by upper-casing them.
TOP     =       top
        .case   -
lowUp:  .byte   LOWUP - TOP, lowup - TOP
        .ident("mixEd") = 3
        .byte   MIXED, .strlen(.string(mixed)), .strat(.string(mixed), 0)
        .define dd 7
        .byte   DD
        .macro  mm p1
        .byte   P1
        .endmacro
        MM      5
        .case   on
Low2:   .byte   Low2 - TOP
        .case
low3:   .byte   .defined(LOW3)
