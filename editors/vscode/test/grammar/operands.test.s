; SYNTAX TEST "source.ca69" "operands"

        lda     ,x+
;                ^ variable.language.register.ca69
;                 ^ keyword.operator.increment.ca69

        ldd     [,--s]
;               ^ punctuation.bracket.ca69
;                 ^^ keyword.operator.decrement.ca69
;                   ^ variable.language.register.ca69
;                    ^ punctuation.bracket.ca69

        leax    message,pcr
;                       ^^^ variable.language.register.ca69

        lda     b,y
;               ^ variable.language.register.ca69
;                 ^ variable.language.register.ca69

        tfr     a,dp
;               ^ variable.language.register.ca69
;                 ^^ variable.language.register.ca69

        pshs    cc,a,b,x
;               ^^ variable.language.register.ca69
;                  ^ variable.language.register.ca69
;                      ^ variable.language.register.ca69

        lda     >$0010
;               ^ storage.modifier.size.ca69
;                ^^^^^ constant.numeric.hex.ca69

        lda     <<0,x
;               ^^ storage.modifier.size.ca69

        lda     [<4,y]
;               ^ punctuation.bracket.ca69
;                ^ storage.modifier.size.ca69

        leax    B16:table,pcr
;               ^^^ storage.modifier.size.ca69
;                  ^ punctuation.separator.size.ca69

        lda     dp:count
;               ^^ storage.modifier.size.ca69

        ldb     #%1010_0101
;                ^^^^^^^^^^ constant.numeric.binary.ca69

        ldb     #0FFh
;                ^^^^ constant.numeric.hex.ca69

        lda     #'A'
;                ^^^ string.quoted.single.ca69

        cmpa    #';'            ; a semicolon
;                ^^^ string.quoted.single.ca69
;                               ^^^^^^^^^^^^^ comment.line.semicolon.ca69

        lda     #.lobyte(addr)
;                ^^^^^^^ support.function.ca69
;                       ^ punctuation.parenthesis.ca69

        aim     #$3F,4,u
;       ^^^ keyword.other.opcode.6309.ca69
;                      ^ variable.language.register.ca69

        tfm     x+,y+
;               ^ variable.language.register.ca69
;                ^ keyword.operator.increment.ca69
;                  ^ variable.language.register.ca69

        lda     count
;               ^^^^^ - variable.language.register.ca69
