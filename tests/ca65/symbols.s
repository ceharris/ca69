; Labels, constants, forward references, cheap locals and unnamed labels.
two     =       2
four    =       two * 2
        .dbyt   later, later - start, four, eight
start:  .byte   two, four
eight   =       four * 2
nine    :=      eight + 1
@loop:  .dbyt   @loop, @next, nine
@next:  .byte   @next - @loop
later:  .dbyt   @loop                   ; a new cheap-local scope
@loop:  .dbyt   @loop
:       .dbyt   :-, :+
:       .dbyt   :--, :-, :+
:       .byte   0
        .dbyt   *, * + 2
