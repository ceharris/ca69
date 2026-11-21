.import stk, base, wk, over, imp
.import __MAIN_START__, __MAIN_SIZE__, __MAIN_LAST__, __MAIN_FILEOFFS__
.import __TAIL_START__, __TAIL_SIZE__, __TAIL_LAST__, __TAIL_FILEOFFS__
        .dbyt stk, base, wk, over, imp
        .dbyt __MAIN_START__, __MAIN_SIZE__, __MAIN_LAST__, __MAIN_FILEOFFS__
        .dbyt __TAIL_START__, __TAIL_SIZE__, __TAIL_LAST__, __TAIL_FILEOFFS__
.segment "DATA"
        .byte $d1, $d2
